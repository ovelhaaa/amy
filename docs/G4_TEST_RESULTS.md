# G4 · Resultados de validação

Primeira candidata incremental na [PR #55](https://github.com/ovelhaaa/amy/pull/55), sobre a G3.1 `1b3ec6ba`. O firmware de referência usa o código de `2cfa28e2`. O painel e o perfil MIDI são opt-in. A persistência e o Performance Lock do granular seguem pendentes.

## Firmware ESP32-P4

- **PASS** · `pio run -d smk-p4 -e guition-editor-8-bench-granular-g3 -j 6` com o core em `C:/.platformio`. O binário tem 1.816.080 bytes ou 16.256 bytes a mais que o binário G3.1 local de 1.799.824 bytes. O PlatformIO reportou 49.116 bytes de RAM estática.
- **PASS** · `python smk-p4/tests/check_blueprint_build.py --voices 8 --sound-library --unified-engine --harmony --full-factory --sound-editor --musical --environment guition-editor-8-bench-granular-g3`. Gates elétricos, adaptador, LVGL 128 KiB e AMY a 48 kHz/256 confirmados na configuração.
- **MANUAL** · Guition, PCM5102A, ES8311, SD, touchscreen, SMK25 e medição de prazos/underruns. Carga de CPU, PSRAM em operação, audição e latência física precisam de [bancada](G4_HARDWARE_QUALIFICATION.md). Nenhum resultado de host substitui esses testes.

## DSP e regressões

- **PASS** · `cmake -S labs/granular -B build/g4/native -G Ninja -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Release`, `cmake --build build/g4/native -j 4` e `ctest --test-dir build/g4/native --output-on-failure`. Suíte DSP com seleção de classes e verificação de pitch de grãos reais em Scale e Chord.
- **PASS** · `smk-p4/tests/run_harmony.ps1`, `smk-p4/tests/run_usb.ps1`, `smk-p4/tests/run_smk25_0142.ps1` e `smk-p4/tests/run_g1_runtime.ps1 -G3 -BaselineRoot ../p4my-g31`. O Audio Owner exercitou troca de engine/fonte, Freeze, Hold e pedal nas duas ordens, Reverse, Panic com fila cheia e identidade das notas. O PCM do AMY manteve SHA-256 `11FAB98798FB56EC284F0723D115C829643ED0DC41E46FAC926C023761FA6BF5`.
- **PASS** · `smk-p4/tests/run_g1_panel.ps1` sem flags, com `-G2` e com `-G3`, usando a biblioteca host LVGL 9.3.0. O teste G4 exercitou os 16 CCs em três páginas, aquisição, gesto de toque, exclusão entre pad musical e comando, waveform real e Panic. As nove capturas de 800 × 480 cobrem GRAIN, Freeze, SAMPLE, SHAPE com MIDI e pads, fontes, diagnóstico, Recording e troca de engine. SD, codec e captura são simulados no teste de interface.
- **PASS** · ASan e UBSan no workflow Linux da PR #55 no commit `7b8046ef`. [Execução](https://github.com/ovelhaaa/amy/actions/runs/48389735998)
- **BLOCKED** · ASan/UBSan local combinado. O Clang/MinGW instalado não contém as bibliotecas de link `libclang_rt.asan_dynamic` para Windows GNU.

## Laboratório e Pages

- **PASS** · `python labs/granular/lab.py --engine build/g4/native/grain_native.exe fixtures build/g4/fixtures` e `python labs/granular/build_web.py build/g4/site/amy/granular --compiler C:/emsdk/upstream/emscripten/em++.bat --fixtures build/g4/fixtures`. O ZIP local usa Emscripten 3.1.62. O workflow de Pages fixa 4.0.22.
- **PASS** · `node labs/granular/worklet_test.mjs build/g4/site/amy/granular/grain.wasm` e `node labs/granular/equivalence.mjs build/g4/native/grain_native.exe build/g4/site/amy/granular/grain.wasm build/g4/equivalence.json`. Os 20 cenários comparados registraram erro pico máximo de 0,001274 FS.
- **FAIL** · `node labs/granular/browser_smoke.mjs` local. HTML, scripts, manifesto e WASM responderam no subcaminho `/amy/granular/` com MIME de WASM correto. Chrome e Chromium headless esgotaram o prazo de 30 s antes de sinalizar áudio ativo. A página local da G3.1 também permaneceu em Áudio desligado no mesmo computador. A validação de exportação no navegador ficou incompleta nesta execução.
- **PASS** · Build de Pages da revisão `2cfa28e2`, com AMY Studio e Granular Lab no mesmo workflow e deploy omitido para a PR. [Execução](https://github.com/ovelhaaa/amy/actions/runs/48390171116)
- **NOT RUN** · Publicação efetiva e validação interativa da rota pública. O endpoint público retornou 404 na auditoria. A ação depende da revisão chegar à branch de deploy. [Passos de integração](G4_REPOSITORY_INTEGRATION.md)

## Parecer

**CONDITIONAL GO** para bancada. A candidata tem build e testes de software do fluxo A–D em recorte inicial. O lançamento físico depende do prazo de áudio e da operação musical confirmada no hardware. O aceite da G4 completa inclui recall persistente e Performance Lock granular, além de resolver a validação de navegador ao publicar.
