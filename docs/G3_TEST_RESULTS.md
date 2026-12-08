# G3 · Resultados de validação

Baseline G2 `b4bf75710423060b6c42739861306f99642d92d7`. Host Windows x86-64 com GCC 14.2, Emscripten 4.0.22 e Node 24. Os caminhos `build/g3/` são relativos à raiz da worktree da G3.

## Motor e laboratório

| Status | Comando ou ensaio | Resultado |
| --- | --- | --- |
| PASS | `cmake -S labs/granular -B build/g3/native -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release`, `cmake --build build/g3/native`, `ctest --test-dir build/g3/native --output-on-failure` | Pressão no pool, divisão entre emitters, duração, scan, Freeze, polifonia, sustain, retrigger, Panic, NaN/Inf, limites e identidade obsoleta. |
| PASS | `g++ -fsanitize=undefined -fsanitize-undefined-trap-on-error` com `labs/granular/test.cpp` e `granular_engine.cpp` | UBSan do DSP em host. |
| BLOCKED | `clang++ -fsanitize=address,undefined` em Windows | O pacote WinLibs local não tem o runtime ASan correspondente. O workflow Linux executou os dois sanitizers com sucesso. |
| PASS | [Workflow Linux](https://github.com/ovelhaaa/amy/actions/runs/48163379994) | Build Native/WASM, equivalência, ASan e UBSan. |
| PASS | `python labs/granular/build_web.py build/g3/web --fixtures build/g3/fixtures` e `node labs/granular/equivalence.mjs` | 16 cenários com seis checkpoints e todas as decisões discretas iguais. Erro máximo PCM 0,001274 FS, RMS máximo 0,000156 FS e desvio de posição/extensão de até 0,007813 frame. |
| PASS | `node labs/granular/browser_smoke.mjs`, Chrome headless | AudioWorklet, upload WAV, acorde com Hold, Freeze, presets, gravação/exportação WAV, round-trip JSON, troca de pool e Panic. |
| PASS | `python labs/granular/lab.py --engine build/g3/native/grain_native.exe fixtures build/g3/fixtures` | 29 WAVs, 7 fontes sintéticas e manifesto com hashes PCM, eventos e métricas. Zero clipes nos 29 WAVs. |
| PASS | `python labs/granular/lab.py --engine build/g3/native/grain_native.exe benchmark build/g3/benchmark` | 24 combinações de pool, emissão, canais, densidade, janelas e interpolação. |

O teste Native/WASM compara PCM float. Aproximadamente 1% dos valores foram idênticos bit a bit neste par de builds. A fase, os intervalos, as identidades, os envelopes e as decisões foram verificados independentemente da proximidade do PCM. Veja [contrato de equivalência](G3_NATIVE_WASM_EQUIVALENCE.md).

## Regressões e integração

| Status | Comando | Cobertura |
| --- | --- | --- |
| PASS | `./smk-p4/tests/run_g1_runtime.ps1 -G3 -BaselineRoot ../p4my-g2` | AMY → PCM → GRANULAR → AMY, Freeze, sustain/release, retirada de fonte, slots sob pressão, Panic, USB simulado, alocação no Audio Owner e PCM AMY idêntico. |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-sample-g2 -j 8` e `check_blueprint_build.py` | Firmware G2 seco, ESP-IDF 5.5.2, PlatformIO 6.1.18, BIN de 1.785.232 B. |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-granular-g3 -j 8` e `check_blueprint_build.py` | Firmware local G3 seco, ESP-IDF 5.5.2, PlatformIO 6.1.18, BIN de 1.796.576 B. |
| PASS | [Build e auditoria ESP32-P4 da CI](https://github.com/ovelhaaa/amy/actions/runs/48164497951/job/147825585394) | Perfil `guition-editor-8-bench-granular-g3`, opção e unidade de compilação granular, diagnósticos presentes e caminho seco. |
| PASS | [Job Sample host](https://github.com/ovelhaaa/amy/actions/runs/48163379957/job/147821574284) | G1, G2, G2 FX, G3, painéis LVGL e comparações de referência. |
| PASS | `run_sound_editor.ps1`, `run_amy.ps1 -Voices 8 -SoundLibrary` | Editor, Runtime AMY, polifonia, library e contratos dos adapters. |
| PASS | `./smk-p4/tests/run_harmony.ps1` | Transformação, notas, leases, sustain, burst e heap. |
| PASS | `./smk-p4/tests/run_host.ps1`, `run_usb.ps1`, `run_smk25_0142.ps1`, `run_performance_lock_0152a.ps1` | Captura, MIDI, SMK25 e Performance Lock. |
| PASS | `run_step_sequencer_016a.ps1`, `run_step_sequencer_midi_016c.ps1`, `run_factory_runtime.ps1` | Sequencer/record/transposição e Factory Runtime. |
| PASS | `run_fx_tests.ps1 all` e [job host da CI](https://github.com/ovelhaaa/amy/actions/runs/48163379957/job/147821574887) | FX, Harmony, Arpeggiator, MIDI e regressões de Runtime. |
| PASS | `build/harmonic_pads_019a1/music.exe` e `build/harmonic_pads_019a1/test.exe build/g3/pads-replay` | Asserções musicais, HOLD, Audio Owner e refresh seletivo LVGL. A primeira execução do wrapper gerou as 19 capturas, mas seu check de proveniência retornou FAIL porque HEAD avançou durante o teste. Os binários foram executados novamente em diretório separado. |
| PASS | `./smk-p4/ui-preview/run_preview.ps1 -LvglOnly`, `./smk-p4/tests/run_g1_panel.ps1 -G2` | LVGL 9.3 e painel SAMPLE. |
| FAIL | `blueprint-live-host` | `ui_blueprint_adapter_test.cpp:202` procura o botão `NEXT >`. A mesma asserção falha na [G2 auditada](https://github.com/ovelhaaa/amy/actions/runs/48134450342/job/147719040551) e na [G3](https://github.com/ovelhaaa/amy/actions/runs/48163379957/job/147821574802). |
| MANUAL | [Roteiro físico](G3_HARDWARE_QUALIFICATION.md) | Guition, saída PCM5102A, ES8311, SD, controladores reais, latência e estabilidade sustentada. |

SHA-256 verificado para o PCM do AMY com G3 opt-in, desabilitada e o baseline G2:
`11FAB98798FB56EC284F0723D115C829643ED0DC41E46FAC926C023761FA6BF5`.

## Benchmark Native

Quatro notas com 65 grãos/s por emitter, Hann, linear, 180 ms, fonte estéreo e blocos de até 256 frames. A memória do objeto Native é 6.840 B. O objeto contém o pool máximo mesmo ao selecionar um limite menor. A tabela é um recorte de `benchmark.json`. Tempos incluem escalonamento do host durante a compilação local.

| Pool | Média µs | p95 µs | p99 µs | Máx. µs | Grãos médios | µs/grão ativo | Descartes | RMS FS |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 68,2 | 95,4 | 181,6 | 475,5 | 5,91 | 11,56 | 808 | 0,0691 |
| 16 | 206,6 | 255,6 | 809,4 | 48.759,1 | 11,56 | 17,88 | 651 | 0,0531 |
| 32 | 291,8 | 522,1 | 1.668,3 | 13.129,5 | 22,65 | 12,89 | 344 | 0,0392 |
| 64 | 509,0 | 688,7 | 3.761,2 | 38.163,5 | 34,95 | 14,56 | 0 | 0,0310 |

## Benchmark WASM

Recorte de `equivalence.json`, com quatro notas, Hermite, 48 kHz, trapezoidal, jitter e fonte estéreo. O módulo usa 32 MiB de memória linear fixa incluindo os dois bancos PCM. Medição no Node, fora do AudioWorklet. O benchmark Native acima usa outro cenário e o relatório completo contém medições pareadas.

| Pool | Média µs | p95 µs | p99 µs | Máx. µs | Grãos médios | Descartes | Pico FS | RMS FS |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 8 | 202,8 | 205,6 | 899,1 | 19.681,6 | 7,81 | 2.304 | 0,391 | 0,0830 |
| 16 | 421,0 | 440,4 | 3.984,0 | 38.010,2 | 15,51 | 2.077 | 0,268 | 0,0584 |
| 32 | 654,2 | 894,3 | 3.594,3 | 17.677,0 | 30,77 | 1.697 | 0,210 | 0,0414 |
| 64 | 1.226,5 | 1.898,6 | 7.519,2 | 25.495,0 | 59,86 | 939 | 0,210 | 0,0302 |

### Imagens ESP32-P4

| Perfil | firmware.bin (B) | DRAM estática ELF (B) |
| --- | ---: | ---: |
| G2 seco | 1.785.232 | 90.208 |
| G3 opt-in | 1.796.576 | 94.956 |

O total de DRAM é a soma de `.dram0/.dram1` data e bss por `riscv32-esp-elf-readelf -SW`.

Tempo, heap em execução, stack, PSRAM e underruns na placa continuam **MANUAL**. Os números de host são independentes do prazo de 5,333 ms da Guition.

## Avaliação técnica das fixtures

No ensaio correlacionado, Fixa, Estimada e Medida apresentaram RMS 0,3926, 0,3111 e 0,3744 FS com o mesmo número de disparos/descartes. Glass Pad teve cosseno L/R de 0,035 e RMS estéreo/mono de 0,0700/0,0504 FS. Frozen Choir, com pool elevado de 16 para 32, passou de 31 para zero descartes no acorde de referência. Os manifestos incluem continuidade numérica, pico, nível mono e saturação por fixture. A avaliação auditiva de cliques, aspereza, movimento da textura e resposta em hardware é **MANUAL**.
