# P4my Studio — E2.5 Report

Integração do runtime real P4my ao AMY Studio, estabilização compartilhada do filtro Juno LPF24, consistência de descoberta do contrato (`58 + 3 = 61`) e otimização mensurável da comunicação em runtime.

## 1. Resumo executivo

A E2.5 entrega o modo **P4my Studio Reference (Experimental)** diretamente dentro de `tools/amy-studio`, reutilizando o mesmo motor Native/WASM compartilhado com o firmware ESP32-P4 (`guition-editor-8`, 48 kHz, 256 frames, 8 vozes, 64 osciladores, 229 patches factory e Parameter Contract v1). O **AMY Studio Legacy** permanece preservado e funcional.

Principais conquistas verificadas:

- **Estabilidade do filtro Juno (E2.5A, `66e1bf41`)**: causa raiz comprovada em `src/filters.c` (linha de atraso `w[0..1]` pré-escalada no Estágio 1 do LPF24) e `src/amy.c` (bypass do slew-rate limiter em retrigger quente). A correção `candB` zerou as `1.076` amostras no teto no replay `gain-juno96.events`, zerou todos os `609` casos do catálogo factory e manteve os 8 controles FM/delay em **0 LSB** contra a E2.4.
- **Descoberta de parâmetros consistente (E2.5B, `45c893b5`)**: remoção da lista hardcoded `[0, 5, 11]` em `runtime.mjs`; manifesto agora publica os `58` parâmetros persistíveis de patch (`patches[0]` e `patches[128]` com `43` editáveis em vez de `2`) separados dos `3` parâmetros de delay de sessão (`64–66`), totalizando `61` descritores.
- **Otimização da comunicação (E2.5C, `85a3aa1b`)**: snapshots incrementais `full`/`delta`/`none`, coalescência de controles contínuos (`ControlCoalescer`, 16 ms), DOM persistente em 10 Hz e instrumentação das 10 métricas solicitadas. Redução de **94,3%–96,7%** nas entradas de parâmetro serializadas e `276` controles coalescidos com `0` drops no benchmark interativo do Studio.
- **Integração completa no Studio (E2.5D–E2.5G, `429320e9`, `57e23d88`)**: abstração `SynthBackend`/`BackendManager`, alternância segura Legacy × P4my, primeira experiência de edição orientada pelo contrato (identidade off-white `#f4efe6` + módulos grafite + acentos laranja, sem ciano), Web MIDI, teclado virtual, painel de Diagnósticos recolhível e exportação/importação validada de snapshots V2 de 160 bytes.
- **Qualificação ponta a ponta**: `16/16` fixtures em **0 LSB** (Native × WASM × Chromium), `18` cenários + `10` casos de borda/falha no Chromium, **9/9 soaks aprovados** (`6` pares alternados `E2.4/E2.5` de `305 s`, par com contenção de `305 s` e soak `velocity 96` de `65 s`, todos com `0` underruns e `0` clipping), Granular Lab aprovado (20 cenários, erro máx `0,001274`) e firmware ESP32-P4 `guition-editor-8` compilado e auditado (`75.080 B` RAM estática, `-8 B` vs E2.4).

**Referência e pilha de PRs** (sem merge automático):
- Commit base: `dc8bf0358c4c6c184afc4ec0670a214aa654e35a` (`codex/p4my-studio-e2-4`)
- Branch: `codex/p4my-studio-e2-5`
- PR #68 (`codex/p4my-e2-2-midi-fix`): `MERGED` (`e1505474`)
- PR #69 (`codex/p4my-studio-e2-3`): `OPEN` (sem alterações)
- PR #71 (`codex/p4my-studio-e2-4`): `OPEN` (sem alterações)

## 2. Arquitetura implementada

Consulte detalhes completos em [STUDIO_BACKEND_ARCHITECTURE.md](STUDIO_BACKEND_ARCHITECTURE.md). Em síntese:

- `tools/amy-studio/js/backends/synth-backend.mjs`: contrato `SynthBackend` e `BackendManager` com invalidação por `sessionToken` e `dispose()` antes da ativação do próximo modo.
- `tools/amy-studio/js/backends/legacy-amy-backend.mjs`: adaptador fino sobre `amyAudioBridge`, `synthStateManager`, `studioKeyboard` e `amyStudioSequencer`.
- `tools/amy-studio/js/backends/p4my-reference-backend.mjs`: importa diretamente os módulos qualificados do Live Lab (`engine.mjs`, `worker.mjs`, `worklet.mjs`, `protocol.mjs`, `performance.mjs`, `pcm.mjs`, `timing.mjs`) sem duplicar fila, geração, propriedade MIDI ou transporte PCM.
- `tools/amy-studio/js/backends/v2-preset.mjs`: envelope JSON/binário `.p4v2` de 160 bytes, validação de CRC/ROM/família/patch e rejeição explícita de `.s3p`/JSON legados.
- `tools/amy-studio/js/ui/p4my-editor-view.mjs` e `p4my-studio-controller.mjs`: UI contextual orientada pelos 61 descritores do contrato, separando apresentação visual do backend.

## 3. Funcionalidades disponíveis no novo modo

- Seletor explícito de modo no topo (`AMY Studio Legacy` vs `P4my Reference · Experimental`) com link para o Live Lab independente.
- Navegação nos **229 patches factory** admitidos (busca textual, filtro Todas/Juno/FM, anterior/próximo).
- Edição real com readback confirmado pelo runtime em grupos dinâmicos:
  - **Juno**: Osciladores, Mixer, Filtro, Envelope, LFO, Modulação.
  - **FM**: Algoritmo (idle), Operadores (níveis, ratios, envelopes A/D, velocity), LFO, Modulação.
  - **Compartilhados & Sessão**: Patch level e delay da sessão (IDs `64–66`, explicitamente separados de overrides persistidos).
- Indicação de valor original, aplicado, pendente e override; parâmetros indisponíveis por patch desabilitados explicitamente (ex.: `Pulse width` no Juno #0).
- Restauração individual e global de overrides do patch.
- Teclado virtual/QWERTY, oitava, velocity, sustain, pitch bend, mod wheel, Panic (`Esc`) e Web MIDI com monitor e proteção de desconexão.
- Exportação e importação validada de snapshots V2 (`JSON` envelope e `.p4v2` bruto de 160 bytes) com pré-visualização de metadados e limitações.
- Painel recolhível de Diagnósticos com as 10 métricas de comunicação, ocupação FIFO, perfis `Performance`/`Balanced`/`Relaxed`/`Safe` (`Safe` padrão) e exportação JSON.

## 4. Capturas da interface

Capturas geradas automaticamente em Chromium 159 (`1440 × 900`) durante `tools/amy-studio/test/p4my_integration.py`, após correção de especificidade CSS dos sliders (`57e23d88`, zero acentos ciano no modo P4my):

### Editor Juno #0 (chassi off-white, módulos grafite, acentos laranja, overrides ativos e Pulse Width indisponível)
![P4my Studio Juno Editor](e2_5_shots/01_p4my_juno_editor.png)

### Editor FM #128 (algoritmo FM #5 e OP2 Level em override, grupos separados)
![P4my Studio FM Editor](e2_5_shots/02_p4my_fm_editor.png)

### Validação e pré-visualização de Snapshot V2 (160 bytes, ROM, CRC e limitações)
![P4my Studio V2 Snapshot Validation](e2_5_shots/03_p4my_v2_snapshot.png)

### Painel secundário recolhível de Diagnósticos (10 métricas e perfil Safe padrão)
![P4my Studio Diagnostics Drawer](e2_5_shots/04_p4my_diagnostics_drawer.png)

### Modo AMY Studio Legacy preservado
![AMY Studio Legacy Preserved](e2_5_shots/05_legacy_mode_preserved.png)

## 5. Investigação do filtro

Detalhes matemáticos, bisect e matriz completa em [FILTER_STABILITY_QUALIFICATION.md](FILTER_STABILITY_QUALIFICATION.md).

A reprodução de `labs/p4my-runtime/test/gain-juno96.events` isolou dois defeitos compartilhados com o firmware ESP32-P4:
1. Em `src/filters.c`, o Estágio 1 do LPF24 (`split_fb`) armazenava `a * input[i]` já escalado em `w[0..1]`, misturando ganhos antigos e novos quando o cutoff caía abruptamente.
2. Em `src/amy.c` (`play_delta` e `hold_and_modify`), `note_on` sempre invalidava `last_filter_logfreq`, ignorando o slew-rate limiter mesmo com `filter_delay` ainda quente.

## 6. Comparação entre soluções avaliadas

Foram comparados 8 builds (`baseline`, `candA`, `candB`, `candC` em `τ = 2 / 5 / 10 / 20 ms` e `candD-reset`) em 46 casos + 5 variantes de replay:

| Candidato | Replay Rails | Replay Hard | Replay PF | Factory-Cutoff PF | No-Bend PF | Res. Steady 2.0 PF | Retrig dt6 bStep | CPU med (µs/bloco) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `baseline` | 1.076 | 797 | 22,3103 | 8,424 | 24,572 | 1,376 | 0,00604 | 291,4 |
| `candA` | 0 | 0 | 0,9772 | 7,696 | 1,206 | 1,376 | 0,00467 | 283,9 |
| **`candB` (selecionado)** | **0** | **0** | **0,9772** | **2,763** | **0,955** | **1,376** | **0,00467** | **289,8** |
| `candC-2ms` | 0 | 0 | 0,9917 | 6,440 | 1,038 | 1,373 | 0,00433 | 284,0 |
| `candC-5ms` | 0 | 0 | 0,9993 | 2,665 | 0,975 | 1,412 | 0,00348 | 275,2 |
| `candC-10ms` | 0 | 0 | 0,9366 | 1,230 | 0,945 | 1,518 | 0,00372 | 297,7 |
| `candC-20ms` | 0 | 0 | 0,9288 | 1,013 | 0,927 | 1,695 | 0,00415 | 352,7 |
| `candD-reset` | 0 | 0 | 0,9772 | 0,912 | 0,955 | 1,376 | 0,00742 | 308,2 |

`candB` foi escolhido porque zera rails e hard clips em todos os 609 casos do catálogo e nas 5 variantes do replay sem distorcer a ressonância estacionária (`1,376` exato), sem custo de `expf()` por bloco e sem o click extra no retrigger observado em `candD-reset` (`0,00742` vs `0,00467`).

## 7. Resultados sonoros

As 13 fixtures históricas da E2.4 foram mantidas intactas e acrescidas de 3 novas fixtures de integração (`studio-juno-v2`, `studio-fm-algo-v2`, `studio-juno-cutoff-retrigger`), totalizando **16 fixtures**:

1. **Equivalência com o novo DSP (`candB`)**:
   - Native × WASM (`qualify.mjs`): **16/16 em 0 LSB** + 2 registros V2 cruzados.
   - Native × Chromium AudioWorklet: **16/16 em 0 LSB**.
2. **Diferença intencional E2.4 × E2.5 (13 fixtures históricas em Native)**:
   - 8 fixtures FM/delay (`delay-contract`, `fm-chord`, `fm-dry`, `fm-echo`, `fm-operators-v2`, `fm-panic`, `fm-ratio`, `fm-retrigger`): **0 LSB / 0,0000 RMS**.
   - 5 fixtures Juno/transição: `juno-contract` (`944 LSB`, `14,9282 rms`, pico `1.142 -> 769`), `juno-cutoff` (`270 LSB`, `2,1325 rms`), `juno-sustain` (`25 LSB`, `0,4621 rms`), `juno-envelope` (`24 LSB`, `0,4336 rms`), `patch-switch` (`24 LSB`, `0,3913 rms`).
3. **Observação cross-libm**: durante a criação de `studio-fm-algo-v2`, `log2f(2.5f)` apresentou divergência de 1 ULP entre `libm` MinGW GCC 14.2 (Windows Native) e `musl libm` Emscripten Clang (`418/73.728` amostras, pico `1 LSB`, RMS `0,075 LSB`). A fixture foi fixada em `ratio = 2.0` (`edit 11 2`) para manter o gate estrito de `0 LSB` entre plataformas.

## 8. Resultados de performance

Todos os ensaios ocorreram no mesmo host Windows (Chromium `159.0.8154.58`), perfil **Safe**, cenário `mixed`, sem descarte de execuções.

### Pares alternados de 305 s (sem contenção sintética, `velocity = 48`)

| Execução | Segundos | Ciclos | Underruns | Missing | Overruns | Clipped | Pico máx (FS) | DSP méd (ms) | P95 / P99 (ms) | Máx (ms) | Drops fila | Memória (B) | Ativas/Sus fim |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `run-1-e24` | 305,17 | 744 | 0 | 0 | 0 | 0 | 0,22501 | 0,0834 | 0,250 / 0,250 | 0,40 | 4.176 | 33.554.432 | 0 / 0 |
| `run-2-e25` | 305,38 | 746 | 0 | 0 | 0 | 0 | 0,06943 | 0,0860 | 0,220 / 0,220 | 0,40 | 4.176 | 33.554.432 | 0 / 0 |
| `run-3-e24` | 305,38 | 745 | 0 | 0 | 0 | 0 | 0,24997 | 0,0823 | 0,250 / 0,250 | 0,40 | 4.176 | 33.554.432 | 0 / 0 |
| `run-4-e25` | 305,18 | 746 | 0 | 0 | 0 | 0 | 0,06732 | 0,0858 | 0,220 / 0,220 | 0,40 | 4.176 | 33.554.432 | 0 / 0 |
| `run-5-e24` | 305,40 | 746 | 0 | 0 | 0 | 0 | 0,24997 | 0,0828 | 0,250 / 0,250 | 0,50 | 4.176 | 33.554.432 | 0 / 0 |
| `run-6-e25` | 305,57 | 744 | 0 | 0 | 0 | 0 | 0,07101 | 0,0870 | 0,220 / 0,220 | 0,50 | 4.176 | 33.554.432 | 0 / 0 |

- **Agregado E2.4**: DSP média `0,0828 ms` (min `0,0823`, max `0,0834`), P95 `0,250 ms`, max `0,50 ms`, pico máx `0,24997 FS`, `0` underruns.
- **Agregado E2.5**: DSP média `0,0863 ms` (min `0,0858`, max `0,0870`), P95 `0,220 ms` (histograma mais fino de `0,02 ms` em `TimingStats` vs `0,05 ms` na E2.4), max `0,50 ms`, pico máx `0,07101 FS` (**10,9 dB** a mais de headroom), `0` underruns.

### Par com contenção sintética (`--contention`, 305 s, `velocity = 48`) e soak `velocity = 96` (65 s)

| Execução | Segundos | Underruns | Missing | Overruns | Clipped | Pico máx (FS) | DSP méd / P95 / máx (ms) | Serialização (full/delta/skip → entradas) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `contention-e24` | 305,17 | 0 | 0 | 0 | 0 | 0,24606 | 0,0715 / 0,250 / 0,80 | n/a |
| `contention-e25` | 305,58 | 0 | 0 | 0 | 0 | 0,06760 | 0,0776 / 0,220 / 0,60 | `148 / 3.104 / 3.503` → `13.710` (vs `412.055` naive, **-96,7%**) |
| `e25-vel96` | 65,18 | 0 | 0 | 0 | 0 | 0,12381 | 0,0858 / 0,220 / 0,40 | `31 / 632 / 729` → `2.843` |

*Análise honesta*: neste host ocioso, **tanto E2.4 quanto E2.5 atingiram 0 underruns** em todos os soaks (inclusive com contenção sintética), indicando que os underruns observados na E2.4 em outra sessão estiveram fortemente ligados à carga concorrente da máquina. O delta de `+3,5 µs` na média DSP da E2.5 representa `<0,07%` do orçamento de bloco (`5,333 ms`).

### Latência digital de resposta (Safe, 35 ciclos, 210 eventos, 0 misses)

| Build | Média geral (frames) | Mediana | P95 / P99 / Máx | Note On média / mediana / P95 |
| --- | ---: | ---: | ---: | ---: |
| E2.4 | 2.342,3 (`48,8 ms`) | 2.350,5 | 2.880 / 2.916 / 3.180 | 2.051,0 / 2.040 / 2.172 |
| E2.5 | 2.333,6 (`48,6 ms`) | 2.242,5 | 2.880 / 2.904 / 2.904 | 2.043,8 / 2.040 / 2.040 |

### 10 métricas de comunicação no modo interativo do Studio (`build/e25-studio-comm.json`)

Sessão real no modo P4my Reference (acordes Juno #0, 100 edições rápidas cutoff/ressonância, troca para FM #128, edição de algoritmo e operadores, acorde de 8 vozes, retorno ao Juno #0, painel de Diagnósticos aberto): `0` underruns, `0` missing, `0` overruns, `0` clipping, `0` drops de fila, `276` controles coalescidos:
- `dspRenderMs`: méd `0,016 ms`, P95 `0,04 ms`, P99 `0,06 ms`, máx `0,40 ms`.
- `commandApplyMs`: méd `0,073 ms`, P95 `0,36 ms`, máx `1,855 ms`.
- `parameterReadMs`: méd `0,027 ms`, P95 `0,10 ms`, máx `0,10 ms`.
- `snapshotBuildMs`: méd `0,038 ms`, P95 `0,08 ms`, máx `0,30 ms`.
- `postMessageMs`: Worker méd `0,028 ms` (máx `0,065 ms`); Main méd `0,021 ms` (máx `0,040 ms`).
- `serialization`: `6` full / `21` delta / `90` skipped → `408` entradas (vs `7.137` naive, **-94,3%**).
- `ackDeliveryMs`: méd `0,409 ms`, P95 `4,05 ms`, máx `6,65 ms`.
- `pcmDeliveryIntervalMs`: méd `5,316 ms` (nominal `5,333 ms`), P95 `11,0 ms`, máx `11,79 ms`.
- `longTasks`: `1` tarefa (`55 ms` na inicialização/troca).
- Atualização de Diagnósticos limitada a `10 Hz` via `requestAnimationFrame` com DOM persistente (sem reconstrução `replaceChildren`).

### Tamanhos de binários

| Artefato | E2.4 | E2.5 | Delta |
| --- | ---: | ---: | ---: |
| `p4my_browser.wasm` | 557.912 B | 561.436 B | +3.524 B |
| Memória linear WASM | 33.554.432 B | 33.554.432 B | 0 B |
| Firmware `guition-editor-8` RAM estática | 75.088 B | 75.080 B | -8 B |
| Firmware `guition-editor-8` Flash | 1.588.146 B | 1.588.248 B | +102 B |

## 9. Compatibilidade de presets

- **Codec V2 de 160 bytes preservado** sem alteração de formato (`p4my_save_overrides_v2` / `p4my_restore_overrides_v2`).
- Validado por `qualify.mjs` (2 registros cruzados Native/WASM), `p4my-backend.test.mjs` e `p4my_integration.py` (exportação, restauração confirmada, rejeição de `.s3p` legado sem tradução silenciosa).
- Limitações explicitadas na UI e na documentação: quantização de tempos de envelope OP em `1/16 ms` no modo denso (`>25` overrides), parâmetros de sessão (`64–66`) fora da máscara V2, chorus/reverb/EQ e extensões V3/V4 fora do registro V2.

## 10. Testes executados

| Status | Comando / Ensaio | Observação |
| --- | --- | --- |
| PASS | `ctest --test-dir build/e25-native --output-on-failure` | 5/5 testes Native |
| PASS | `gain_qualify.py --replay` e `--catalog` (`build/e25-gain`) | 0 rails nas 5 variantes e em 609/609 casos |
| PASS | `labs/p4my-runtime/filter_qualify.py` | 8 candidatos comparados (`candB` selecionado) |
| PASS | `node --test labs/p4my-runtime/test/transport.test.mjs` | 20/20 (incl. delta sync e `ControlCoalescer`) |
| PASS | `npm --prefix tools/amy-studio test` | Unitários Studio + backend P4my (LF normalizado em `juno-rom.js` no checkout Windows) |
| PASS | `node labs/p4my-runtime/qualify.mjs ... build/e25-parity` | 16/16 fixtures em 0 LSB + 2 registros V2 cruzados |
| PASS | `node labs/p4my-runtime/test/qualifier.mjs ... build/e25-interrupt` | Rejeição de relatório antigo após interrupção |
| PASS | `python labs/p4my-runtime/browser_test.py build/e25-site --reference ...` | 16/16 fixtures Chromium em 0 LSB + manifest `58+3=61` |
| PASS | `browser_test.py --profile safe --response-cycles 35` (E2.4 e E2.5) | 210 eventos, 0 misses em ambos |
| PASS | `node tests/test_html_refs.js` | `tools/amy-studio/index.html` e `docs/studio/index.html` |
| PASS | `python tools/amy-studio/test/browser.py` | Legacy Studio validado sobre `docs/amy.*` (HEAD 4.0.22) + layout staged |
| PASS | `python tools/amy-studio/test/p4my_integration.py` | 18 cenários + 10 edge/fault checks + 5 capturas |
| PASS | `python build/e25-studio-comm.py` | 10 métricas em uso interativo do Studio |
| PASS | 6 × 305 s Safe alternados (`E2.4, E2.5, E2.4, E2.5, E2.4, E2.5`) | 6/6 com 0 underruns, 0 missing, 0 overruns, 0 clipped |
| PASS | 2 × 305 s Safe com `--contention` (`E2.4` e `E2.5`) | 2/2 com 0 underruns; pico E2.5 11,2 dB menor |
| PASS | 1 × 65 s Safe `velocity = 96` (E2.5) | 0 underruns, 0 clipping (pico `0,12381 FS`) |
| PASS | Granular Lab (`ctest`, `lab.py fixtures`, `build_web.py`, `worklet_test.mjs`, `equivalence.mjs`) | 20 cenários, erro máx `0,001273766` |
| PASS | `pio run -d smk-p4 -e guition-editor-8` + `check_blueprint_build.py` | RAM `75.080 B`, Flash `1.588.248 B` |
| BLOCKED | `make deploy-web` local para `docs/amy.wasm` legado | `C:\emsdk` local é Emscripten `3.1.62` (não inline AudioWorklet como `4.0.22` do CI) |
| NOT RUN | Execução do workflow CI `deploy-pages.yml` (Emscripten `4.0.22`) | Aguarda push / abertura do PR |
| MANUAL | ESP32-P4 físico, DAC PCM5102A/I²S e SMK25 V2 real | Compilação e loopback não substituem bancada física |

### Critérios de aceitação

| Critério | Status |
| --- | --- |
| Inicialização do backend P4my dentro do Studio | PASS |
| Reprodução do runtime compartilhado original | PASS |
| Edição real de parâmetros Juno e FM | PASS |
| Readback coerente pelo runtime | PASS |
| Descoberta correta (`58 + 3 = 61`) | PASS |
| Preservação de equivalência PCM (0 LSB) | PASS |
| Compatibilidade dos presets V2 (160 B) | PASS |
| Troca segura entre backends | PASS |
| Ausência de regressões críticas de MIDI | PASS |
| Preservação do Studio Legacy | PASS |
| Diagnóstico e correção compartilhada do filtro Juno | PASS |
| Desempenho A/B medido em condições controladas | PASS |
| Builds de referência aprovados | PARTIAL (`deploy-pages` CI 4.0.22 pendente) |
| Validação física em hardware P4 + SMK25 | MANUAL |

## 11. Limitações

- `C:\emsdk` local está em **Emscripten 3.1.62 (Clang 19.0.0)**, enquanto o CI usa **4.0.22** (necessário para inlining de AudioWorklet no bundle legado `docs/amy.js`). Os artefatos P4my e Granular Lab compilaram e passaram com 3.1.62; o smoke do Studio Legacy rodou sobre o bundle `docs/amy.js` + `docs/amy.wasm` já versionado em `HEAD`.
- Checkout Windows com `core.autocrlf=true` reescreve `tools/amy-studio/js/juno-rom.js` para CRLF; `test/rom.js` exige LF.
- Todos os ensaios Chromium foram executados em modo headless com software loopback; latência física MIDI/DAC não foi medida.

## 12. Riscos remanescentes

- **Divergência 1 ULP em `log2f(2.5f)`** entre `libm` GCC 14.2 e `musl libm` Emscripten Clang; manter atenção ao criar novas fixtures com ratios fracionários não-diádicos.
- **Carga concorrente em navegadores desktop**: embora os 9 soaks locais tenham atingido 0 underruns, perfis experimentais (`Performance`, `Balanced`, `Relaxed`) não devem ser promovidos a padrão sem testes extensivos em múltiplas plataformas.
- **Ausência de teste físico do `candB` no ESP32-P4**: confirmar comportamento auditivo e CPU real da função `scan_max` em `play_delta`/`hold_and_modify` durante o próximo ensaio de bancada.

## 13. Recomendações para a E3

1. Validar o PR no CI Linux (Emscripten `4.0.22`), confirmando o passo de integração do P4my Studio no `deploy-pages.yml`.
2. Executar bancada física ESP32-P4 + PCM5102A + SMK25 V2 com `candB`, incluindo varreduras agressivas de cutoff e chords de 8 vozes em `velocity = 96–127`.
3. Construir sobre `P4myReferenceBackend` os editores especializados Juno-106 e DX7 FM (mantendo o contrato v1 como única fonte de verdade).
4. Avaliar proposta de upstream em `shorepine/amy` para o patch mínimo de `src/filters.c` + `src/amy.c`.
5. Evoluir gerenciador de bibliotecas e persistência V2/V3/V4 somente após estabilidade confirmada em hardware.

Dados estruturados completos: [STUDIO_E2_5_RESULTS.json](STUDIO_E2_5_RESULTS.json).
