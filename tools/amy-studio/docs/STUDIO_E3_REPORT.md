# P4my Studio — E3 Report: Juno Sound Designer & Musical Workflow

Transformação do editor Juno do **P4my Studio Reference** em um instrumento musical especializado, expressivo e orientado pelo **Parameter Contract v1**, acompanhada do fechamento das pendências residuais da E2.5.

---

## 1. Resumo executivo

A E3 entrega o **P4my · Juno Sound Designer** diretamente sobre o runtime real compartilhado com o firmware ESP32-P4 (`guition-editor-8`, 48 kHz, blocos de 256 frames, 8 vozes, 64 osciladores, 229 patches factory, correção `candB` do LPF24 e V2 de 160 bytes), sem segundo motor de áudio e sem alterar o DSP.

Principais entregas verificadas:

- **Fechamento da E2.5 em commits separados** (`8043f2c1`, `d85986e6`): ordenação causal estrita entre edições coalescidas e `Note On` sem atrasar liberações (`Note Off`, `Sustain Off`, `Panic`), `ParameterRequestTracker` eliminando confirmações/erros obsoletos em ACKs antigos e restauração do caso cross-libm `ratio FM 2,5` fora do gate estrito de `0 LSB`.
- **Biblioteca reutilizável de controles orientados pelo contrato** (`258b7d29`): `RotaryKnob` (hero/md/sm), `VerticalFader`, `HorizontalSlider`, `EnumSelector` (pills filtradas por bitmask e `<select>`), `ToggleControl`, `parameter-math.mjs` e visualizadores SVG leves (`FilterResponseView`, `AdsrEnvelopeView`, `LfoWaveView`).
- **Interface P4my · Juno Sound Designer** (`064e89aa`, `f47c196f`): chassi off-white quente (`#f4efe6`), módulos grafite (`#262422`), acentos laranja (`#e86f1c` / `#ffa563`), zero predominância de ciano, fluxo subtrativo `DCO → MIXER → FILTER LPF24 → ADSR/AMP → FX`, Patch Browser refinado, categorias espelhadas de `factory_catalog.inc` em módulo separado, Performance Dock acessível em desktop e abas contextuais em `800×480`.
- **Qualificação ponta a ponta**: `18/18` fixtures determinísticas em **0 LSB** (Native × WASM × Chromium), `1/1` fixture cross-libm classificada (`peak 1 LSB`, `RMS 0,0753 LSB`), `609/609` casos de ganho + `5/5` variantes do replay `gain-juno96.events` com **0 rails**, **3/3 soaks de 305 s no perfil Safe** (`0` underruns, `0` missingFrames, `0` overruns, `0` clipping, `0` OOM), Granular Lab aprovado (20 cenários) e firmware ESP32-P4 `guition-editor-8` compilado e auditado (`75.080 B` RAM, `1.588.248 B` Flash, delta `0 B`).

**Branch e histórico** (base `cbdd6905`, sem merge automático):
- `8043f2c1` — `fix(p4my-runtime,studio): enforce causal edit-before-NoteOn order and guard stale parameter ACKs`
- `d85986e6` — `test(p4my-runtime): restore FM ratio 2.5 cross-libm check separate from 0-LSB gate`
- `258b7d29` — `feat(studio): add reusable contract-driven controls, SVG visualizers, and Juno editorial tags`
- `064e89aa` — `feat(studio): implement P4my Juno Sound Designer layout, refined browser, and responsive dock`
- `f47c196f` — `fix(studio): prevent dock overlap and polish Juno desktop layout and labels`
- `e558a5b4` — `test(studio): add E3 Juno fixtures, mod event replay, and Chromium qualification suite`

---

## 2. Correções da E2.5 (Seções 2.1–2.3)

### 2.1 Ordenação causal de comandos (`8043f2c1`)
- **`labs/p4my-runtime/web/protocol.mjs` (`ControlCoalescer`)**: adicionados `hasPending()`, `cancelKey(key, reason)`, `flushKeys(predicate)` e callback `onInvalidated`. Comandos de liberação (`off`, `on` com `velocity = 0`, `sustain 0`, `allOff`, `soundOff`) nunca disparam flush nem esperam atrás de edições contínuas; `panic` e `load` invalidam explicitamente a fila pendente; `on` (`velocity > 0`), `sustain 1` e topologia (`57`) realizam flush síncrono antes do envio.
- **`tools/amy-studio/js/backends/p4my-reference-backend.mjs`**: o callback de envio passado para `Performance` faz flush automático antes de qualquer `Note On` (cobrindo QWERTY, teclado virtual, toque, Web MIDI e chamadas diretas de API). Comandos MIDI `bend`/`mod` cancelam a chave pendente correspondente; `resetParameter` cancela a edição pendente do mesmo ID em vez de enviá-la antes do `clear`; `resetAllOverrides` cancela edições pendentes de patch (`scope === "patch"`).

### 2.2 Confirmações obsoletas de parâmetros (`8043f2c1`)
- **`tools/amy-studio/js/backends/parameter-tracker.mjs` (`ParameterRequestTracker`)**: separa explicitamente as 5 dimensões exigidas:
  1. `latestIntent` (última intenção do usuário)
  2. `queued` (aguardando na janela de coalescência, sem `seq`)
  3. `inFlight` (enviado com `seq`, `epoch`, `intentId`)
  4. `applied` (lido exclusivamente de `engine.parameterSnapshot`)
  5. `lastAck` (resultado da última confirmação recebida)
- Uma nova edição coalescida **nunca herda** o `seq` da solicitação anterior em trânsito. ACKs atrasados (sucesso ou erro) só encerram `inFlight` quando `seq` coincide exatamente; caso exista `queued` mais recente, `status` permanece `"Aguardando envio"` e `error` permanece `null`. Em `clearAll`, um `intentWatermark` garante que edições feitas depois do envio não sejam apagadas.
- Regressões cobertas em `labs/p4my-runtime/test/transport.test.mjs` (`20/20 PASS`) e `tools/amy-studio/test/p4my-backend.test.mjs` (`9/9 PASS`).

### 2.3 Divergência cross-libm (`d85986e6`)
- Restaurada como fixture classificada separadamente em `labs/p4my-runtime/fixtures_cross_libm.json` (`studio-fm-algo-ratio-2p5`, `classification: "cross-libm"`, tolerância `1 LSB / 0,15 RMS`).
- `qualify.mjs` e `browser_test.py` preservam o **gate estrito de 0 LSB** em `fixtures.json` e reportam o cenário cross-libm em chave dedicada (`crossLibmFixtures` / `crossLibm`) sem ocultar a divergência nem alterar o DSP.
- Medido entre Native (MinGW GCC 14.2) e WASM (Emscripten 3.1.62 `musl libm`): **`peak: 1 LSB`**, **`RMS: 0,0753 LSB`**, **`418 / 73.728` amostras divergentes** (`withinTolerance: true`).

---

## 3. Arquitetura da interface

- **Separação estrita**: `p4my-editor-view.mjs` e os módulos em `js/ui/controls/` não acessam Worker, AudioWorklet nem APIs internas do AMY; toda alteração percorre `P4myStudioController → P4myReferenceBackend → Worker → Runtime`.
- **Fluxo visual Juno**:
  1. `DCO / Oscillator` (chips de disponibilidade real, `PWM`, `Detune`).
  2. `Mixer` (faders verticais `Main`, `Sub`, `Noise`, `Patch` + knob bipolar `Pan`).
  3. `Filter · LPF24` (destaque com knobs hero `Cutoff` log e `Resonance`, `Env Amt`, `Keytrack` + SVG LPF24).
  4. `Envelope ADSR` (faders verticais `A/D/S/R` + SVG interativo `ENVELOPE_NORMAL`).
  5. `LFO` (`Rate` log, `Depth`, pills de `Onda`/`Destino` + SVG estático).
  6. `Modulation` (banner `SOURCE ──(AMOUNT · POLARITY)──▶ DEST`, switch LED `Enable`, `Amount`, pills filtradas).
  7. `FX & Performance` (sub-bloco `PATCH (V2)` com `Velocity sensitivity` separado de `SESSÃO · DELAY (FORA DO V2)` com `Time`, `Fdbk`, `Mix`).
- **Compatibilidade preservada**: `P4my · FM Editor`, `AMY Studio Legacy`, `Live Lab` e `Granular Lab` permanecem intactos.
- **Comparação A/B**: auditada em `smk-p4/components/amy_runtime/sound_edit.h` e `labs/p4my-runtime/api.h`. Como `edit::State.compare` não é exposto pela ABI congelada v1, o chip `A/B: ABI v1` documenta explicitamente a ausência sem simular um A/B fictício no frontend.

---

## 4. Componentes reutilizáveis

Detalhes completos em [STUDIO_UI_COMPONENTS.md](STUDIO_UI_COMPONENTS.md):

- `tools/amy-studio/js/ui/controls/parameter-math.mjs` (curvas, formatação pt-BR, bitmask de enum, matemática exata LPF24/`ENVELOPE_NORMAL`/LFO).
- `tools/amy-studio/js/ui/controls/param-controls.mjs` (`RotaryKnob`, `VerticalFader`, `HorizontalSlider`, `EnumSelector`, `ToggleControl`, `OverrideIndicator`, `ResetControl`, `ValueDisplay` + tooltip semântico).
- `tools/amy-studio/js/ui/controls/synth-visualizers.mjs` (`FilterResponseView`, `AdsrEnvelopeView`, `LfoWaveView`).
- `tools/amy-studio/js/ui/juno-editorial-tags.mjs` (categorias espelhadas de `factory_catalog.inc` em módulo separado).

---

## 5. Cobertura de parâmetros Juno

Verificada por teste automatizado (`tools/amy-studio/test/p4my-ui.test.mjs`) contra `smk-p4/components/amy_runtime/parameter_contract.inc`: **25/25 parâmetros Juno e compartilhados** (`0–3, 17–28, 48–56`) + **3/3 parâmetros de delay da sessão** (`64–66`), totalizando **28/28 controles** no Juno Sound Designer.

Guia operacional: [JUNO_SOUND_DESIGNER_GUIDE.md](JUNO_SOUND_DESIGNER_GUIDE.md).

---

## 6. Metodologia das visualizações

1. **Resposta LPF24 (`FilterResponseView`)**: implementa exatamente as equações e clamps de `dsps_biquad_gen_lpf_f32` em `src/filters.c` (`f ∈ [0,0001, 0,45]`, `q ∈ [0,51, 8,0]`, taper de Q acima de `f = 0,38`, `w0 ≥ 0,01/(2π)`), cascateando dois estágios (`|H24| = |H1|²`). Eixo de frequência logarítmico (`20 Hz–20 kHz`), amplitude em dB (`-36..+24 dB`), linha de cutoff, marcador tracejado de pico de envelope, ponto de pico ressonante e chips de modulação. Rotulada como **modelo estático** antes das modulações dinâmicas por voz.
2. **Envelope ADSR (`AdsrEnvelopeView`)**: reproduz a curva exponencial `ENVELOPE_NORMAL` de `src/envelope.c` (`EXP_RATE = -4,328085`). Escala temporal comprimida por `log1p(ms/20)` para manter os 4 estágios legíveis; **Sustain** é representado como nível com largura fixa ilustrativa explicitamente sinalizada. Três alças arrastáveis enviam alterações reais pelo contrato v1.
3. **Forma de onda LFO (`LfoWaveView`)**: gera `Sine`, `Triangle`, `Saw down`, `Saw up` e `Pulse` de forma **estática**, indicando explicitamente que a fase instantânea do LFO não é exposta pelo runtime.

---

## 7. Capturas em diferentes resoluções

Todas as capturas foram geradas automaticamente em Chromium `159.0.8154.58` contra o runtime WASM real (`tools/amy-studio/test/p4my_e3_qualify.py`), com **zero overflow horizontal** em todas as 5 resoluções:

| Resolução | `scrollWidth / innerWidth` | `scrollHeight` | Status |
| --- | ---: | ---: | --- |
| `1920 × 1080` | `1920 / 1920` | `1631` | PASS |
| `1440 × 900` | `1440 / 1440` | `1674` | PASS |
| `1366 × 768` | `1366 / 1366` | `1756` | PASS |
| `1024 × 768` | `1024 / 1024` | `2600` | PASS |
| `800 × 480` (abas) | `800 / 800` | `1284` | PASS |

### Desktop `1920 × 1080`
![Juno Sound Designer 1920x1080](e3_shots/01_juno_1920x1080.png)

### Desktop `1440 × 900`
![Juno Sound Designer 1440x900](e3_shots/02_juno_1440x900.png)

### Laptop `1366 × 768`
![Juno Sound Designer 1366x768](e3_shots/03_juno_1366x768.png)

### Compact Desktop `1024 × 768`
![Juno Sound Designer 1024x768](e3_shots/04_juno_1024x768.png)

### `800 × 480` — Aba Filtro LPF24
![Juno Sound Designer 800x480 Filtro](e3_shots/05_juno_800x480_filter.png)

### `800 × 480` — Aba ADSR
![Juno Sound Designer 800x480 ADSR](e3_shots/06_juno_800x480_adsr.png)

### FM Editor preservado
![FM Editor preservado](e3_shots/07_fm_editor_preserved.png)

### Pré-visualização de Snapshot V2 (160 bytes)
![Snapshot V2 preview](e3_shots/08_v2_snapshot_preview.png)

### Painel recolhível de Diagnósticos
![Diagnósticos drawer](e3_shots/09_diagnostics_drawer.png)

### AMY Studio Legacy preservado
![Studio Legacy preservado](e3_shots/10_legacy_studio_preserved.png)

---

## 8. Resultados de equivalência sonora e regressão

Duas novas fixtures determinísticas foram adicionadas (`studio-juno-e3-bass` e `studio-juno-e3-lfo-mod`, incluindo suporte ao evento `mod` em `labs/p4my-runtime/runner.cpp` e `test/reference.mjs`):

| Ensaio | Resultado |
| --- | --- |
| Native × WASM (`qualify.mjs`, 18 fixtures determinísticas) | **PASS** — `18/18` em **0 LSB** + 2 registros V2 cruzados (CRC/ROM) |
| Native × WASM (`fixtures_cross_libm.json`, `ratio FM 2,5`) | **PASS (classificado)** — `peak 1 LSB`, `RMS 0,0753 LSB`, `418/73.728` amostras |
| Native × Chromium AudioWorklet (`browser_test.py --reference`) | **PASS** — `18/18` em **0 LSB** + `1` cross-libm (`peak 1 LSB`, `RMS 0,0753 LSB`) |
| `qualifier.mjs` (isolamento de execução interrompida) | **PASS** |
| `gain_qualify.py --replay` (`gain-juno96.events`, 5 variantes) | **PASS** — `0` rails (`prePcm16` headroom `5,99–6,24 dBFS`) |
| `gain_qualify.py --catalog` (609 casos, 229 patches) | **PASS** — `0` rails |
| Granular Lab (`ctest`, `worklet_test.mjs`, `equivalence.mjs`) | **PASS** — 20 cenários, erro máx `0,001274` |
| ESP32-P4 `guition-editor-8` + `check_blueprint_build.py` | **PASS** — RAM `75.080 B` (`22,9%`), Flash `1.588.248 B` (`9,5%`), delta `0 B` |

**Nota sobre cenários musicais**: os 5 fluxos (`Bass`, `Lead`, `Pad` 8 vozes + sustain + delay, `Brass` com sweep de cutoff/ressonância sustentado e `Experimental` com LFO/Mod/troca rápida/reset) foram executados contra o runtime WASM real no Chromium (`0` clipped, `0` underruns, `0` notas presas). Como o agente não possui capacidade auditiva, a avaliação musical foi validada por telemetria e PCM determinístico — não por escuta humana.

---

## 9. Resultados de estabilidade e performance (perfil Safe)

### Três sessões sequenciais de 305 s

| Sessão | Duração | Underruns | Missing | Overruns | Clipped | OOM | Pico máx | DSP méd / P95 / P99 / Máx (ms) | Memória WASM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: |
| Soak 1 — Reprodução normal (`mixed`) | 305 s | 0 | 0 | 0 | 0 | 0 | `0,0093` | `0,137 / 0,30 / 0,32 / 4,50` | 33.554.432 B |
| Soak 2 — Juno Sound Designer UI + SVG ativos (639 ciclos, 8 vozes) | 305,13 s | 0 | 0 | 0 | 0 | 0 | `0,0500` | `0,131 / 0,20 / 0,26 / 3,02` | 33.554.432 B |
| Soak 3 — Carga musical + `--contention` | 305 s | 0 | 0 | 0 | 0 | 0 | `0,0280` | `0,144 / 0,30 / 0,40 / 4,50` | 33.554.432 B |

Métricas detalhadas de UI/comunicação durante o Soak 2 (305,13 s com Diagnósticos aberto):
- **DOM incremental**: `161.551` atualizações, média `0,275 ms`, máx `15,85 ms`.
- **Visualizadores SVG (`rAF` coalescido)**: `6.911` redraws, média `0,389 ms`, máx `4,85 ms`.
- **Serialização delta**: `2 full / 7.030 delta / 3.704 skipped` → `37.824` entradas enviadas (vs `~654.896` naive, **-94,2%**).
- **Intervalo PCM no Worklet**: média `5,333 ms` (nominal `5,333 ms`), P95 `11,0 ms`, P99 `11,5 ms`.
- **ACK delivery**: média `1,389 ms`, P95 `8,15 ms`, P99 `12,45 ms`.
- **Long tasks**: `2` tarefas (total `191 ms`, máx `138 ms`).
- **Erros de console/página**: `0`.

### Latência digital de resposta (Safe, 35 ciclos, 210 eventos, 0 misses)

- **Geral**: média `2.343,8` frames (`48,8 ms`), mediana `2.350,5`, P95 `2.892`, P99 `2.904`, máx `3.228`.
- **Note On**: média `2.040,0` frames (`42,5 ms`), desvio `0`.
- **Chord**: média `2.019,4` frames.
- **Note Off**: média `2.665,4` frames.
- **Sustain Off**: média `2.881,4` frames.
- **Bend**: média `2.409,7` frames.
- **Retrigger**: média `2.047,2` frames.

Perfil **Safe** permanece como padrão. Nenhum perfil experimental foi promovido.

---

## 10. Funcionalidades ainda indisponíveis

- **Comparação A/B em tempo real**: `edit::State.compare` existe no firmware, mas não está exposto na ABI v1 congelada.
- **Troca direta de forma de onda do DCO**: não exposta pelo Parameter Contract v1.
- **Chorus, Reverb, EQ, Delay Sync e sincronização BPM do LFO**: fora do Parameter Contract v1.
- **Matriz arbitrária de modulação**: mantida apenas a rota única suportada pelo firmware.
- **Redesenho especializado do editor FM e diagrama gráfico de algoritmos**: reservado para E4.
- **Sincronização física USB com ESP32-P4 e migração LVGL/GeaStack**: fora do escopo da E3.

---

## 11. Limitações

- **Emscripten local (`3.1.62`) vs CI (`4.0.22`)**: os artefatos P4my e Granular Lab compilaram localmente com `3.1.62`; o bundle legado `docs/amy.js`/`docs/amy.wasm` requer `4.0.22` (`deploy-pages.yml`).
- **Checkout Windows CRLF em `juno-rom.js`**: `test/rom.js` exige LF em `tools/amy-studio/js/juno-rom.js`; demais testes do pacote Studio passaram normalmente.
- **Avaliação auditiva e hardware físico**: todos os ensaios Chromium foram executados em modo headless com software loopback. Bancada física ESP32-P4 + DAC PCM5102A/I²S + SMK25 V2 permanece `MANUAL`.
- **Dock no desktop**: em `1440×900` o dock inferior permanece em fluxo normal (não sobrepõe módulos nem bloqueia arrastes/capturas de página inteira). Em telas `≤ 840 px`, o teclado possui botão de recolher/expandir para acesso rápido aos módulos.

---

## 12. Recomendações para E4 — FM Sound Designer

1. Reutilizar diretamente `param-controls.mjs` (`RotaryKnob`, `VerticalFader`, `HorizontalSlider`, `EnumSelector`, `ToggleControl`) e `ParameterRequestTracker` na E4.
2. Projetar o seletor e diagrama visual dos **32 algoritmos DX7** lendo a tabela real `algorithms[33]` (sem cópia divergente).
3. Organizar operadores `OP1–OP6` destacando visualmente **carriers vs moduladores** conforme a topologia ativa.
4. Avaliar exposição opcional de `edit::State.compare` (A/B nativo) apenas se houver extensão aditiva aprovada da ABI.
5. Executar bancada física ESP32-P4 + PCM5102A + SMK25 V2 e validar o workflow `deploy-pages.yml` no CI Linux (`4.0.22`).

---

## Critérios de aceitação (Seção 26)

| Critério | Status |
| --- | --- |
| Todos os controles expostos funcionam no motor real | **PASS** |
| Parameter Contract v1 permanece como fonte de verdade | **PASS** |
| Interface visualmente distinta e musicalmente organizada | **PASS** |
| Visualizações representam os parâmetros reais ou explicitam limitações | **PASS** |
| Edição de timbres mais eficiente que o editor genérico da E2.5 | **PASS** |
| Controles de performance permanecem acessíveis | **PASS** |
| Sem regressões críticas de MIDI (incl. causal ordering & ACK guard) | **PASS** |
| Correção `candB` do filtro LPF24 permanece funcional | **PASS** |
| Compatibilidade V2 (160 B) preservada | **PASS** |
| Editor FM e Studio Legacy permanecem operacionais | **PASS** |
| Desempenho e estabilidade dentro dos limites (3 × 305 s Safe) | **PASS** |
| Workflow CI `deploy-pages.yml` (Emscripten `4.0.22`) | **NOT RUN** (aguarda push / PR) |
| Avaliação auditiva humana e bancada física ESP32-P4 + SMK25 V2 | **NOT RUN / MANUAL** |

Dados estruturados completos: [STUDIO_E3_RESULTS.json](STUDIO_E3_RESULTS.json).
