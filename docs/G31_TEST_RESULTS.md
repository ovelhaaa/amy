# G3.1 · Resultados de validação

## Baseline e arquitetura

A PR #53 e `origin/codex/p4my-g3-granular` apontavam para `60fecd6dbeff4591265efab968044161053a4db8`. As dependências G0, G0.1, G1 e G2 continuam empilhadas. As mudanças usam o motor portátil compartilhado por Native, WASM e o perfil ESP32-P4 opt-in. `specs.md` descreve o outro alvo, SMK-S3. O alvo desta PR é o P4my definido pela especificação da G3.1.

`baseline.py` recria 29 fixtures originais, as fontes PCM, presets, 24 benchmarks e a equivalência em 16 casos, e grava hashes SHA-256 em `provenance.json`. A baseline local fica em `../p4my-g3/build/g31-provenance`. A CI Linux também grava o log de ASan/UBSan. Os renderizadores legados da G3 e da G3.1 produziram o mesmo SHA-256 PCM nos 48 cenários pareados.

## Resultados pareados

Fonte e eventos iguais em cada linha, a 48 kHz, blocos de até 256 frames, quatro emitters, pool 16 e grãos de 500 ms. A energia permanece Dinâmica nas três políticas desta tabela.

| Cenário | Política | Pico do pool | Primeiro grão máx. | Contribuição isolada máx. | RMS FS |
| --- | --- | ---: | ---: | ---: | ---: |
| Drone | Quota fixa | 4 | 0 ms | 15,54 ms | 0,1209 |
| Drone | Adaptativa | 16 | 0 ms | 15,54 ms | 0,1799 |
| Drone | Reserva | 13 | 0 ms | 15,54 ms | 0,1713 |
| Entrada progressiva | Quota fixa | 16 | 0 ms | 15,46 ms | 0,2081 |
| Entrada progressiva | Adaptativa | 16 | 270 ms | 280,29 ms | 0,2198 |
| Entrada progressiva | Reserva | 16 | 0 ms | 15,46 ms | 0,2284 |

A matriz cobre 2.250 renderizações e registrou zero clipes, pico máximo de 0,95 FS e RMS integral de 0,0057–0,8468 FS. O arquivo `level-matrix.csv` tem dados de ocupação, descartes, crest, variação durante sustentação e guard. Smooth Wrap reduziu o maior passo adjacente de 0,4191 FS a 0,0106 FS na fixture descontínua. A fonte de alta correlação manteve o guard ativo por 111.406 frames de 120.000 em Dinâmica; compare os WAVs em volume igualado antes de concluir sobre o envelope de nível.

## Custo e precisão

O objeto Native passou de 6.840 para 8.472 bytes. Recorte local pareado de quatro notas, fonte estéreo, Hermite, 300 ms e 65 grãos/s. Valores por bloco em µs, incluindo efeitos do escalonamento do host.

| Pool | G3 média / p95 / p99 / máx. | G3.1 Dinâmica média / p95 / p99 / máx. | Ocupação média G3 / G3.1 |
| ---: | ---: | ---: | ---: |
| 8 | 54,8 / 66,9 / 95,7 / 384,2 | 69,9 / 96,0 / 128,7 / 145,7 | 6,08 / 6,08 |
| 16 | 95,7 / 150,0 / 168,3 / 187,1 | 125,9 / 159,3 / 234,9 / 841,6 | 12,19 / 12,18 |
| 32 | 182,5 / 242,5 / 274,7 / 290,3 | 237,4 / 329,0 / 402,4 / 458,3 | 24,23 / 24,25 |
| 64 | 309,7 / 425,1 / 493,7 / 773,8 | 423,4 / 592,5 / 745,3 / 1197,0 | 47,06 / 47,09 |

Nos 16 cenários legados Native/WASM, erro pico 0,001274 FS e RMS máximo 0,000156 FS. Nos quatro novos, pico 0,001190 FS e RMS máximo 0,000174 FS. O desvio de posição ficou em até 0,007813 frame. As decisões de scheduler e ownership continuaram iguais dentro do contrato. O medidor de frames com guard ativo variou em até 65 frames entre backends ao cruzar o limiar de ganho; esse contador não participa da admissão. O WASM usa 32 MiB fixos. Os resultados de tempo no Node ficam separados em `equivalence.json`.

## Validação local

| Status | Ensaio | Resultado |
| --- | --- | --- |
| PASS | `ctest --test-dir build/g31/native --output-on-failure` | Pressão, redistribuição, sustain, Panic, Freeze editável, pitch, NaN/Inf e bordas mínimas. |
| PASS | `node labs/granular/equivalence.mjs …` e `node labs/granular/worklet_test.mjs …` | 20 cenários pareados, uploads incompletos/fora de ordem, ownership, limite de gravação e Panic. |
| PASS | `node labs/granular/browser_smoke.mjs …` e `python -m zipfile -t build/g31/browser/browser-take.zip` | Chrome headless com AudioWorklet, sample WAV, Hold/Freeze, Web MIDI simulado, troca de pool, A/B e exportações. |
| PASS | `python labs/granular/lab.py --engine … fixtures build/g31/fixtures` | 69 WAVs sintéticos sem clipes e manifesto com hashes, eventos, benchmarks e checkpoints. |
| PASS | `python labs/granular/comparisons.py … --baseline …` e `--matrix` | 48 benchmarks pareados e 2.250 medições de nível. |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-granular-g3 -j 6` e `check_blueprint_build.py` | Firmware opt-in seco com 1.799.744 B, incremento de 3.168 B sobre o build auditado G3. |
| PASS | `run_g1_runtime.ps1 -G3 -BaselineRoot ../p4my-g2` | AMY/PCM/Granular, retenção de fonte, Panic, sustain, alocação e USB simulado. PCM AMY igual à G2. |
| PASS | `run_g1_runtime.ps1 -G2 -SharedFx` | Impulso, seno, ruído, chorus/EQ, caudas e atenuação de 16.000 para 1.570 no caminho G2. |
| PASS | `run_preview.ps1`; `run_amy.ps1 -Voices 8 -SoundLibrary`; `run_blueprint_adapter.ps1 -Voices 8 -SoundLibrary` | 23 telas, AMY e Sound Library, paginação, pré-seleção e confirmação no navegador de patches atual. |
| PASS | `run_host.ps1`, `run_usb.ps1`, `run_smk25_0142.ps1`, `run_harmony.ps1`, `run_performance_lock_0152a.ps1`, `run_arp_015.ps1`, `run_step_sequencer_016a.ps1`, `run_step_sequencer_midi_016c.ps1`, `run_fx_tests.ps1`, `run_factory_runtime.ps1`, `run_sound_editor.ps1`, `run_g1.ps1`, `run_g2.ps1` | Regressões de host. O teste de Performance Lock passou na repetição após a compilação dos objetos Harmony. |
| PASS | Linux ASan/UBSan na [CI da PR #54](https://github.com/ovelhaaa/amy/actions/runs/48324462996/job/148375663370) | DSP G3.1 sob Clang com os dois sanitizers. |
| MANUAL | [Roteiro de bancada G3](G3_HARDWARE_QUALIFICATION.md) e [Freeze G3.1](G31_FREEZE_AND_POSITION.md) | Guition, PCM5102A, ES8311, SMK25 físico, SD, VBUS, prazo completo, heap/PSRAM, underruns e audição. |

## Parecer

**CONDITIONAL GO** para exploração em host e bancada. A política padrão entrega mais ocupação em monofonia e antecipa os ataques no cenário ensaiado. O ganho de expressividade vem com ocupação maior, custo adicional por bloco e guard frequente no material mais correlacionado. A adoção no perfil de produção da G4 depende do prazo físico de 5,333 ms, audição e validação da pilha USB/SD. A rota aninhada `/amy/granular/` passou pelo smoke test local, com `application/wasm`. A URL pública retorna HTTP 404 até a alteração chegar à `main` e executar o deploy.
