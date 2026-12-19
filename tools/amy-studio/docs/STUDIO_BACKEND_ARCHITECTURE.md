# Arquitetura de Backends do AMY Studio (E2.5D–E2.5G)

## 1. Auditoria das dependências legadas

Antes da E2.5, `tools/amy-studio` acoplava toda a interface diretamente aos globais do backend legado (`docs/amy.js` + `miniaudio`):

- `window.amyAudioBridge`: áudio WebAudio, unlock no primeiro `pointerdown`/`keydown`, comandos wire e Panic.
- `window.synthStateManager`: estado do patch legado, undo/redo e serialização `.s3p`/JSON.
- `window.studioKeyboard`: teclado virtual e atalhos globais de teclado.
- `window.amyStudioSequencer`, `window.AMY_FACTORY_PATCHES`, `window.esp32HardwareSync`.
- O listener global `unlock()` em `tools/amy-studio/js/studio-app.js` capturava cliques em todo o documento para iniciar o WASM legado.

Nenhuma dessas estruturas usava o contrato de 61 parâmetros nem o runtime compartilhado do ESP32-P4.

## 2. Abstração `SynthBackend` e `BackendManager`

Os novos módulos em `tools/amy-studio/js/backends/` isolam a UI do transporte de síntese:

- [`synth-backend.mjs`](../js/backends/synth-backend.mjs): define a classe base `SynthBackend` (ciclo de vida `init`/`start`/`stop`/`dispose`, `getCapabilities`, `getPatches`, `loadPatch`, `noteOn`/`noteOff`/`setSustain`/`setPitchBend`/`setModWheel`/`handleMidiMessage`/`panic`, leitura/escrita/reset de parâmetros, `getState`, `getDiagnostics`, `exportPreset`/`importPreset`) e `BackendManager`, responsável por:
  - Troca serializada com `sessionToken` monotônico.
  - `dispose()` completo do backend anterior antes de inicializar o próximo.
  - Preservação seletiva de preferências compatíveis (`octave`, `velocity`, `midiChannel`, `midiDeviceId`, `latencyProfile`).
- [`legacy-amy-backend.mjs`](../js/backends/legacy-amy-backend.mjs): adaptador fino sobre os globais legados sem alterar o DSP, presets `.s3p` ou UX do AMY Studio Legacy. Em `dispose()`, interrompe o sequencer, limpa teclas ativas, envia `panic()` e suspende o `AudioContext`.
- [`p4my-reference-backend.mjs`](../js/backends/p4my-reference-backend.mjs): integra o runtime Native/WASM real do firmware `guition-editor-8` sem duplicar código crítico.

### Reuso direto do núcleo do Live Lab

`P4myReferenceBackend` importa em runtime os módulos já qualificados do artefato staged em `<meta name="p4my-runtime-base">` (`docs/p4my-runtime/` no servidor local, `../p4my-runtime/` no GitHub Pages):

- `engine.mjs` (propriedade exclusiva do Worker + `AudioWorklet` consumidor de PCM + barreiras/gerações).
- `worker.mjs`, `worklet.mjs`, `pcm.mjs`, `timing.mjs`.
- `protocol.mjs` (`CommandQueue`, `ControlCoalescer`, validação e `FM_ALGORITHM_PARAM_ID = 57`).
- `performance.mjs` (propriedade MIDI por sequência, proteção de liberações e Panic em desconexão).

## 3. Sequência segura de troca de modo e isolamento

A seleção entre **AMY Studio Legacy** e **P4my Reference · Experimental** ocorre em `#studioModeBar` (`tools/amy-studio/index.html` + `p4my-studio-controller.mjs`):

1. `window.__studioActiveBackend` bloqueia listeners globais do backend inativo (teclado, atalhos, `unlock()` em `studio-app.js` e `keyboard.js`).
2. `unlock()` ignora cliques dentro de `#studioModeBar`, impedindo o boot acidental do WASM legado ao trocar de modo.
3. Na saída do modo P4my, `P4myReferenceBackend.dispose()` incrementa `lifecycleToken`, encerra MIDI, descarta callbacks pendentes, chama `engine.stop()` (encerrando `AudioContext` e Worker) e limpa `parameterRequests`.
4. Na falha de `init()` do modo P4my (por exemplo, ABI incompatível no `build.json` ou HTTP 404), o controlador ainda exibe `#p4myWorkspace` com `#p4ErrorBanner` visível e mantém `#p4StartBtn` desabilitado quando não há manifesto válido (`57e23d88`).
5. **Nenhuma tradução silenciosa** é feita entre presets `.s3p`/JSON legados e snapshots V2 do P4my.

## 4. Descoberta consistente de parâmetros (E2.5B: `58 + 3 = 61`)

Na E2.4, `labs/p4my-runtime/web/runtime.mjs` ainda continha `export const parameters = [0, 5, 11]`, deixando `manifest.patches[].parameters` limitado a 2 entradas nos patches #0 e #128. Na E2.5B:

- O manifesto e o runtime distinguem explicitamente:
  - **58 parâmetros de patch** persistíveis em V2 (IDs `0–57`), refletidos em `profile.parameterCount = 58` e `parameterContract.patchParameterCount = 58`.
  - **3 parâmetros de sessão** (delay: IDs `64, 65, 66`), refletidos em `parameterContract.sessionParameterCount = 3`, **excluídos** de `patches[].parameters` e do registro V2.
  - **61 descritores no total** (`parameterContract.totalCount = 61`, `version = 1`).
- `manifest.patches[].parameters` passou a consultar `p4my_patch_editable(id, p)` para os 58 IDs de patch (`patches[0].parameters.length = 43` e `patches[128].parameters.length = 43` na E2.5 vs `2` na E2.4).
- O catálogo funciona apenas como capacidade preliminar; após a materialização do patch no Worker, a disponibilidade e os valores definitivos vêm exclusivamente de `p4my_parameter_state`.
- `verifyManifestStructure()` em `p4my-reference-backend.mjs` e `validateManifest()` em `engine.mjs` rejeitam divergências de ABI, versão de contrato, contagens ou catálogo de patches.

## 5. Otimização da comunicação em runtime (E2.5C)

- **Sincronização incremental no Worker (`worker.mjs`)**: publica `parameterMode: "full"` na carga/reset/algoritmo FM, `"delta"` com apenas os índices modificados durante edições e `"none"` quando não há mudança — reduzindo em **94,3%–96,7%** o número de entradas serializadas nas sessões medidas.
- **Coalescência de controles contínuos (`ControlCoalescer` em `protocol.mjs`)**: agrupa movimentos rápidos em janela de 16 ms preservando sempre o valor final e realizando flush obrigatório antes de barreiras, `Note On`, reset ou snapshot V2.
- **Métricas instrumentadas (`TimingStats` em `timing.mjs`, sem alocação no caminho crítico)**:
  1. `dspRenderMs` (Worker)
  2. `commandApplyMs` (Worker)
  3. `parameterReadMs` (Worker)
  4. `snapshotBuildMs` (Worker)
  5. `postMessageMs` (Worker e main thread)
  6. `serialization` (`fullSnapshots`, `deltaSnapshots`, `skippedSnapshots`, `totalEntriesSent`)
  7. Frequência de atualização visual limitada via rAF (`10 Hz` no painel de diagnóstico)
  8. Custo de atualização DOM (mapa persistente `<dd>` sem `replaceChildren` recorrente)
  9. `pcmDeliveryIntervalMs` (Worklet)
  10. `longTasks` (`PerformanceObserver` na main thread) + `ackDeliveryMs`
- Os perfis `Performance`, `Balanced`, `Relaxed` e **`Safe` (padrão)** foram preservados.

## 6. Snapshots V2 de 160 bytes (E2.5G)

Implementado em [`v2-preset.mjs`](../js/backends/v2-preset.mjs) e conectado aos novos RPCs transferíveis `saveV2`/`restoreV2` no Worker (`p4my_save_overrides_v2` / `p4my_restore_overrides_v2`):

- Suporta envelope JSON versionado (`format: "p4my-v2-snapshot"`) e binário bruto `.p4v2` (160 bytes).
- Valida comprimento, CRC32, identidade de ROM (`romCompatibility`), `patchId` materializado e família antes de habilitar a confirmação de restauração.
- Rejeita explicitamente arquivos legados `.s3p`/JSON com mensagem clara (`IncompatibilityError`).
- Limitações documentadas na UI e no preview:
  - Modo denso (`>25` overrides) quantiza tempos de envelope OP em `1/16 ms` e demais escalares em `0,01`; ratios, depth e LFO rate preservam float IEEE-754.
  - Delay de sessão (IDs `64–66`), chorus, reverb e EQ ficam fora do registro V2.
  - Macros estendidas (V3) e rotas customizadas (V4) possuem contratos separados.

## 7. Escopo adiado e evolução para a E3

A arquitetura deixa prontos os pontos de extensão sem acoplar o backend aos componentes visuais:

- Editores especializados Juno e FM (substituindo apenas `p4my-editor-view.mjs` sobre os mesmos 61 descritores).
- Visualização gráfica de algoritmos FM e envelopes DX7 completos (quando o contrato evoluir).
- Novo engine de efeitos, matriz de modulação estendida, biblioteca completa de presets e sincronização USB física com o ESP32-P4.
