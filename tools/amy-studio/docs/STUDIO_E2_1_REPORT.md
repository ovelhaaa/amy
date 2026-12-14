# E2.1 — Fundação portátil do runtime P4my

A qualificação local reproduziu o mesmo PCM estéreo Int16 em Native e WASM nos dez cenários. Juno 0 e FM 128 passaram por materialização, eventos e renderização no runtime musical do P4my. Os dois alvos também produziram registros V2 byte a byte idênticos e decodificaram os registros gerados pelo outro alvo.

## Arquitetura

O laboratório [p4my-runtime](../../../labs/p4my-runtime) compila `amy_runtime.cpp` pelo caminho não ESP do próprio componente. Lê a lista de fontes C do AMY e suas definições do CMake do firmware. As opções de perfil seguem `guition-editor-8`: oito vozes, biblioteca, motor unificado, harmonia, biblioteca factory completa e editor. `runtime_config.h` e `factory_supported.inc` admitem 229 patches. O orçamento é de oito osciladores por voz (64 no engine). A configuração inclui admissão de recursos, reinício de fase FM, reverb, chorus e echo pré-alocados e DSP em ponto fixo. O perfil de 256 frames vem do firmware P4 e prevalece aqui sobre os 128 frames iniciais sugeridos na especificação do SMK-S3.

O adaptador usa `Runtime::apply()`, `loadPendingPatch()` e `render()`. Note On, Note Off, sustain e bend entram na fila musical usada pelo USB, como comandos já tipados. Panic usa a transição global. Overrides passam pelo mailbox e pela implementação em `sound_edit_runtime.inc`, incluindo a identificação de componentes Juno e a topologia FM. FX passa pelo mailbox real. A API copia um bloco PCM para o buffer do chamador e consulta a configuração AMY inicializada para gerar o manifesto. O Studio continua usando seu backend web atual.

O primeiro link WASM falhou em símbolos do lock dos Wasm Workers e das entradas CV JS. O define `AMY_OFFLINE_WASM` seleciona o caminho sem workers e sem hooks JS em `src/amy.c` e `src/cv_trigger.c`. É uma mudança pontual de integração de plataforma, candidata a upstream como opção de build headless. Os algoritmos AMY, o runtime do firmware, o Granular Lab e os codecs NVS seguem pelo código existente. O mesmo proprietário executa eventos e renderização em ambos os alvos. `amy_sysclock64()` usa amostras renderizadas, o adaptador usa a contagem de frames para os timestamps de comandos e a inicialização do AMY semeia seu gerador de ruído. As leituras de relógio de parede do runtime medem duração de serviços e ficaram fora do traço comparado.

## PCM e estado

Execução local em Windows x64, GCC/MinGW 14.2.0, Node 24.11.1 e Emscripten 4.0.22. ROM SHA-256 `3e76efb6519174663fb81073fa4e8332130489b991b4d3c6825535e1e8516a5e`. Definições e opções por alvo, capacidades por patch, identidade ROM e revisão ficam em `native-build.json` e `wasm-build.json`. Picos e RMS abaixo estão em LSB Int16, calculados sobre os dois canais intercalados sem ajuste de ganho. Os estados discretos foram iguais em cada bloco.

| Cenário | Pico Native/WASM | RMS Native/WASM | Erro máximo | RMS da diferença |
| --- | ---: | ---: | ---: | ---: |
| Juno, ataque e release | 562 | 112,440 | 0 | 0 |
| FM, acorde de oito notas e bend | 3828 | 461,590 | 0 | 0 |
| FM, retrigger e velocity zero | 787 | 194,961 | 0 | 0 |
| Juno, sustain e soltura | 584 | 125,259 | 0 | 0 |
| FM, Panic e nova nota | 769 | 156,772 | 0 | 0 |
| Juno, cutoff 1500 Hz | 562 | 127,468 | 0 | 0 |
| FM, nota seca | 785 | 146,764 | 0 | 0 |
| FM, ratio 3,5 | 785 | 147,319 | 0 | 0 |
| Juno → FM durante execução | 785 | 171,640 | 0 | 0 |
| FM, echo de 120 ms | 785 | 159,304 | 0 | 0 |

O ataque medido até 90% do pico RMS por bloco foi de 21,33 ms para Juno e 5,33 ms para FM. Após Note Off, a cauda permaneceu abaixo de −40 dB relativos ao pico após 208,00 ms e 21,33 ms, respectivamente. A resolução do método é um bloco. O RMS da diferença contra a execução sem edição ou efeito foi de 92,010 LSB para cutoff, 158,211 LSB para ratio e 44,342 LSB para echo, medido nas janelas das fixtures. Isso verifica efeito no PCM além da leitura de parâmetros.

A medição local sustenta igualdade amostra a amostra. Os limites de regressão entre toolchains são pico da diferença e diferença de pico de até 4 LSB, RMS da diferença e diferença de RMS de até 0,5 LSB e diferença de envelope de até um bloco. A margem de poucos LSB permite arredondamento localizado sem aceitar mudanças sustentadas. A comparação usa a mesma ordem de amostras, sem alinhamento por deslocamento. As janelas de sinal e os estados esperados capturam falhas que passariam numa comparação de duas saídas silenciosas.

## Prova de presets

Foi usado diretamente `encodeV2/decodeV2` de `user_presets_v2.h`. Cada alvo gerou um Juno 0 esparso e um FM 128 denso, ambos de 160 bytes. Cada decoder verificou patch, família, máscara, sequência, nome e todos os valores ativos. No FM, o nível 45,123 retornou 45,12 e o tempo 13,101 ms retornou 13,125 ms. Os ratios foram preservados. Ambos os alvos rejeitaram uma alteração de payload com CRC antigo e uma identidade ROM alterada com CRC recalculado. A prova reutiliza o formato existente e opera em memória e arquivos locais de teste.

## Validação

| Status | Tipo e comando |
| --- | --- |
| PASS | Native e WASM real. `cmake -S labs/p4my-runtime -B build/e2-native -G Ninja -DCMAKE_BUILD_TYPE=Release`, `emcmake cmake -S labs/p4my-runtime -B build/e2-wasm -G Ninja -DCMAKE_BUILD_TYPE=Release`, `cmake --build` e `node labs/p4my-runtime/qualify.mjs build/e2-native/p4my_offline.exe build/e2-wasm/p4my_offline.js build/e2-results`. |
| PASS | Runtime Native real e mock de NVS. `ctest --test-dir build/e2-native --output-on-failure` executou factory, PCM do editor, comandos USB musicais e adaptador NVS V2. `python smk-p4/tests/generate_factory_library.py --check` verificou o catálogo. |
| PASS | Studio, testes de estado e spies. `npm --prefix tools/amy-studio test` (20 casos Node mais verificações de catálogo/inventário e paridade de comandos) e `node tests/test_html_refs.js`. O arquivo gerado do teste ROM exigiu LF no checkout Windows com autocrlf; os bytes versionados foram usados na execução. |
| PASS | Studio, navegador e WASM real. `make deploy-web TARGET= PYTHON=python` (Git Bash com wrapper local para o Emscripten Windows), `PORT=3145 node tools/amy-studio/server.js` e `python tools/amy-studio/test/browser.py` com Chromium 159.0.8154.6. WebAudio a 48 kHz e picos PCM de repouso/nota/soltura/nota/Panic em 0/2205/0/2145/0. Suspensão 2229/0, sem erros de navegador. |
| PASS | Granular Lab. Build Native e CTest (1/1), `python labs/granular/build_web.py build/e2-grain-web`, `node labs/granular/worklet_test.mjs build/e2-grain-web/grain.wasm` e `node labs/granular/equivalence.mjs build/e2-grain/grain_native.exe build/e2-grain-web/grain.wasm build/e2-grain-equivalence.json` (20 cenários, erro máximo 0,001274). |
| PASS | Firmware ESP32-P4. `pio run -d smk-p4 -e guition-editor-8` e auditoria de perfil passaram no [job do firmware](https://github.com/ovelhaaa/amy/actions/runs/49379249477/job/151973101910). |
| MANUAL | ESP32-P4 físico, saída I²S, placa/DAC, USB e armazenamento. Com o perfil audível `guition-editor-8-bench` e a [montagem documentada](../../../smk-p4/README.md), reproduzir nota Juno, acorde FM e sustain. Trocar o patch com uma nota soando, executar Panic e desconectar e reconectar o SMK25. Registrar 48 kHz, reprodução estéreo, contagem de underruns, liberação de todas as notas e retorno da execução sem reboot. |

No CI, a [qualificação dedicada](https://github.com/ovelhaaa/amy/actions/runs/49379249351) passou com GCC 13.3.0 em Linux. O artefato registrou pico e RMS da diferença de 0 LSB nos dez cenários. O [workflow Pages](https://github.com/ovelhaaa/amy/actions/runs/49379249369) também passou em Studio Node, WASM recompilado, smoke em Chromium e checks do Granular Lab. A equivalência é do caminho PCM offline. Ela não mede a etapa DMA, latência de áudio do navegador, o caminho de hardware do ESP32-P4 nem o comportamento de todos os patches sob todos os controles. O build do laboratório não inclui o motor de samples/granular ou tarefas periféricas do firmware. A prova dos codecs cobre V2 esparso e denso. O WASM qualificado usa o runner Node e uma única instância por proprietário.

## Escopo proposto para E2.2

Usar o mesmo alvo musical em um protótipo AudioWorklet sem filesystem de Node. Negociar taxa e capacidades por manifesto. Adaptar os blocos de 256 ao quantum do navegador com um FIFO pré-alocado e testar continuidade, underruns e lifecycle em navegador. Expor primeiro seleção factory, performance e os overrides já qualificados. Se a taxa negociada diferir de 48 kHz, medir reamostragem e latência antes de ativar o perfil. Manter a coleta física separada da qualificação Native/WASM.
