# E2.5A — Qualificação de Estabilidade do Filtro Juno LPF24

## 1. Resumo da causa raiz

A saturação reproduzida na E2.4 em `labs/p4my-runtime/test/gain-juno96.events` (patch Juno #0, `velocity = 96`: `1.076` amostras no teto PCM16, pico pré-PCM16 de `1,63048 FS`, pico pós-filtro interno de `22,31027`) decorreu de **dois defeitos distintos no caminho compartilhado do AMY** (comum a Native, WASM e ESP32-P4):

1. **Histórico de entrada pré-escalado no Estágio 1 do LPF24 (`src/filters.c`)**: nas quatro variantes `split_fb` (`dsps_biquad_f32_ansi_split_fb_once`, `_twice_fixedzeros`, `_once_fixedzeros` e `_twice_fixedzeros` não-BFP), o Estágio 1 armazenava `x0 = a * input[i]` dentro da linha de atraso `w[0..1]`, enquanto o Estágio 2 já armazenava `v[1..2]` sem escala e aplicava `a` apenas após somar o numerador. Quando o cutoff sofria queda abrupta (por exemplo, de `~21,6 kHz` para `~600 Hz`), o ganho `|a|` caía cerca de 517× entre blocos; a soma `x0 + 2*x1 + x2` misturava amostras antigas escaladas por `a_old` com a amostra nova escalada por `a_new`, injetando um impulso artificial `~3 * a_old * input` em um integrador de segunda ordem (ganho DC `~172×`) propagado em cascata pelo Estágio 2.
2. **Ignorar o slew-rate limiter de cutoff em retrigger quente (`src/amy.c`)**: em `play_delta` e `hold_and_modify`, o `note_on` sempre limpava `last_filter_logfreq`, contornando `MAX_DELTA_FILTER_LOGFREQ_DOWN` mesmo quando `synth[osc]->filter_delay` ainda carregava energia (porque `reset_filter(osc)` permanece comentado para evitar cliques).

O ganho master atua **após** a conversão PCM16 já saturada, portanto nunca recuperaria o sinal original.

## 2. Correção selecionada (`66e1bf41`, `candB`)

A correção foi aplicada exclusivamente no núcleo compartilhado (`src/filters.c` e `src/amy.c`), preservando a mesma matemática nos alvos Native, WASM e ESP32-P4:

- **`src/filters.c`** (ambos os caminhos BFP e float):
  - Passa a armazenar `x0 = input[i]` sem escala em `w[0..1]` e aplica `a` sobre a soma `(x0 + 2*x1 + x2)`, alinhando o Estágio 1 ao Estágio 2.
  - No ramo BFP, ajusta `bbits = nheadroom16(SHIFTL(MAX(state_max, max_val), 2))` e `cbits = nheadroom16(SHIFTL(MAX(SHIFTL(state_max, 1), max_val), 2))` para manter headroom determinístico no multiplicador de ponto fixo.
- **`src/amy.c`**:
  - Em `play_delta` e `hold_and_modify`, só zera/salta `last_filter_logfreq` no `note_on` quando `scan_max(synth[osc]->filter_delay, 2 * FILT_NUM_DELAYS) == 0` (voz fria). Vozes com estado quente mantêm o limite de slew-rate.

### Avaliabilidade para upstream

O patch é **mínimo, neutro de plataforma, sem mudança de API pública** e preserva integralmente os caminhos BFP e float. Não introduz limiter, não atenua ganho global e não altera ressonância em regime estacionário. É um candidato direto para submissão ao upstream `shorepine/amy` após validação física em hardware.

## 3. Comparação entre os 8 candidatos (`labs/p4my-runtime/filter_qualify.py`)

Métricas extraídas diretamente de `tools/amy-studio/docs/STUDIO_E2_5_RESULTS.json` (46 casos por candidato + 5 variantes de replay + benchmark de CPU):

| Candidato | Replay Rails | Replay Hard | Replay Post-Filter | Replay Pre-PCM16 | Factory-Cutoff PF | No-Bend Rails | No-Bend PF | Pior PF (46 casos) | Pior Pre-PCM16 | Res. Steady 2.0 PF | Res. Abrupt 2.0 PF | Retrig dt6 bStep | Sweep Fast PF | Control FM #128 PF | CPU med (µs/bloco) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `baseline` | 1.076 | 797 | 22,3103 | 1,6305 | 8,424 | 1.420 | 24,572 | 20,753 | 1,5431 | 1,376 | 1,544 | 0,00604 | 0,822 | 0,000 | 291,4 |
| `candA` (só `filters.c`) | 0 | 0 | 0,9772 | 0,4889 | 7,696 | 0 | 1,206 | 2,279 | 0,8702 | 1,376 | 1,541 | 0,00467 | 0,817 | 0,000 | 283,9 |
| **`candB` (SELECIONADO)** | **0** | **0** | **0,9772** | **0,4889** | **2,763** | **0** | **0,955** | **2,279** | **0,8702** | **1,376** | **1,541** | **0,00467** | **0,817** | **0,000** | **289,8** |
| `candC-2ms` (exp. τ=2 ms) | 0 | 0 | 0,9917 | 0,4889 | 6,440 | 0 | 1,038 | 2,021 | 0,8702 | 1,373 | 1,569 | 0,00433 | 0,808 | 0,000 | 284,0 |
| `candC-5ms` (exp. τ=5 ms) | 0 | 0 | 0,9993 | 0,4889 | 2,665 | 0 | 0,975 | 2,280 | 0,8701 | 1,412 | 1,534 | 0,00348 | 0,815 | 0,000 | 275,2 |
| `candC-10ms` (exp. τ=10 ms) | 0 | 0 | 0,9366 | 0,4889 | 1,230 | 0 | 0,945 | 2,222 | 0,8700 | 1,518 | 1,517 | 0,00372 | 0,778 | 0,000 | 297,7 |
| `candC-20ms` (exp. τ=20 ms) | 0 | 0 | 0,9288 | 0,4889 | 1,013 | 0 | 0,927 | 2,102 | 0,8697 | 1,695 | 1,455 | 0,00415 | 0,785 | 0,000 | 352,7 |
| `candD-reset` (`reset_filter`) | 0 | 0 | 0,9772 | 0,4889 | 0,912 | 0 | 0,955 | 2,279 | 0,8702 | 1,376 | 1,541 | 0,00742 | 0,817 | 0,000 | 308,2 |

### Por que `candB` foi selecionado

- **Sobre `candA`**: ambos zeram todos os rails e hard clips, mas `candB` reduz `factory-cutoff postFilterPeak` de `7,696` para `2,763` e `no-bend postFilterPeak` de `1,206` para `0,955` ao impedir o bypass de slew em vozes quentes.
- **Sobre suavização exponencial (`candC`, τ = 2 / 5 / 10 / 20 ms)**: `τ = 2 ms` enfraquece a contenção em `factory-cutoff` (`6,440` vs `2,763`), enquanto `τ = 10 ms` e `20 ms` adicionam `expf()` por bloco (`352,7 µs/bloco` em `20 ms`) e **distorcem o pico de ressonância estacionária `2.0`** de `1,376` para `1,518` (`10 ms`) e `1,695` (`20 ms`). `candB` mantém `1,376` exato.
- **Sobre `candD-reset` (`reset_filter` no retrigger)**: embora derrube `factory-cutoff` para `0,912`, **aumenta o degrau de descontinuidade (click) no retrigger** de `0,00467` (`candB`) para `0,00742`.

## 4. Replay de `gain-juno96.events` e catálogo de 609 casos (`build/e25-gain`)

### Replay (`P4MY_GAIN_DIAGNOSTICS=ON`, `candB`)

| Variante | Rails AMY | Hard | Soft | Pico Pós-Filtro | Pico Pré-PCM16 | Pico Master Out | Headroom Pré-PCM16 (dBFS) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `captured` | 0 | 0 | 0 | 0,9772 | 0,48885 | 0,12219 | 6,216 |
| `delay-off` | 0 | 0 | 0 | 0,9772 | 0,48730 | 0,12180 | 6,244 |
| `factory-cutoff` | 0 | 0 | 0 | 2,7629 | 0,49101 | 0,12274 | 6,178 |
| `no-bend` | 0 | 0 | 0 | 0,9546 | 0,50182 | 0,12543 | 5,989 |
| `no-sustain` | 0 | 0 | 0 | 0,9772 | 0,49401 | 0,12347 | 6,125 |

Comparado ao baseline E2.4 (`captured`: `1.076` rails, `797` hard, `259` soft, `postFilter = 22,3103`, `prePcm16 = 1,6305`; `no-bend`: `1.420` rails, `postFilter = 24,572`), todas as 5 variantes passaram a operar com **zero saturações** e ~6 dB de headroom pré-PCM16.

### Catálogo completo (609 casos, 229 patches admitidos)

- Total de casos executados: **609**
- `runtimeRails`: **0**
- `amyPcm16Rails`: **0**
- `hard`: **0**
- `soft`: **0**

## 5. Separação explícita de equivalência, diferença sonora e estabilidade

1. **Equivalência entre plataformas com o novo DSP (`candB`)**:
   - **Native × WASM (`qualify.mjs`)**: `16/16` fixtures em **0 LSB** de diferença máxima + 2 registros V2 cruzados.
   - **Native × Chromium AudioWorklet (`browser_test.py --reference`)**: `16/16` fixtures em **0 LSB** de diferença máxima.
2. **Diferença sonora E2.4 × E2.5 (13 fixtures históricas em Native)**:
   - As **8 fixtures FM e delay** (`delay-contract`, `fm-chord`, `fm-dry`, `fm-echo`, `fm-operators-v2`, `fm-panic`, `fm-ratio`, `fm-retrigger`) permaneceram **0 LSB / 0,0000 RMS**.
   - As **5 fixtures Juno / transição** refletem exclusivamente a correção intencional do LPF24: `juno-contract` (`944 LSB`, `14,9282 rms`, pico `1.142 -> 769`), `juno-cutoff` (`270 LSB`, `2,1325 rms`), `juno-sustain` (`25 LSB`, `0,4621 rms`), `juno-envelope` (`24 LSB`, `0,4336 rms`) e `patch-switch` (`24 LSB`, `0,3913 rms`).
3. **Comparação de estabilidade em runtime real (Chromium Safe)**:
   - Soak `velocity = 96` (65 s, `mixed`): **0 clipped**, `0 underruns`, `0 missingFrames`, pico observado `0,12381 FS`.
   - Soaks `velocity = 48` (305 s, `mixed`): pico máximo observado caiu de `0,24997 FS` (E2.4, encostado no teto pós-master de `0,25 FS`) para `0,07101 FS` (E2.5) — **10,9 dB de headroom adicional** (e `0,24606 -> 0,06760 FS`, **11,2 dB**, sob `--contention`).

## 6. Limitações

- Os ensaios de qualificação rodaram em host Windows (MinGW GCC 14.2 Native + Emscripten 3.1.62 WASM + Chromium headless). A validação auditiva e de deadline real em ESP32-P4 + DAC I²S permanece `MANUAL`.
