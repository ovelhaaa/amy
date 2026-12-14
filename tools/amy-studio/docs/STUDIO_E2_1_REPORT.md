# P4my Studio — E2.1 Portable Runtime Foundation

A qualificação executou o próprio runtime P4my em Native e em WASM. Os nove cenários produziram PCM idêntico nos dois alvos e os dois registros de preset V2 passaram pela decodificação cruzada. A base foi a `main` após E1, em `48ee2fb03a899438fbfebb4d97f0f414bec373e0`. Os comandos e a API experimental estão no [laboratório](../../../labs/p4my-runtime/README.md).

## Arquitetura e perfil executados

`Runtime::begin` configura AMY, pré-aloca chorus, echo e reverb, materializa a base e reserva deltas para o serviço. O perfil tem 48 kHz, blocos de 256 frames, PCM estéreo e 64 osciladores reservados para oito vozes musicais. O catálogo admite 229 IDs. O patch Juno 4 usa seis osciladores por voz e o FM 135 usa oito. A ROM `src/patches.h` tem SHA-256 `3e76efb6519174663fb81073fa4e8332130489b991b4d3c6825535e1e8516a5e`. O codec usa o prefixo `0x3e76efb6`.

O laboratório compila `amy_runtime.cpp` e a mesma lista de fontes e definições AMY do ESP-IDF, lidas do próprio `CMakeLists.txt` do componente. A lista permanece nesse arquivo para os runners host do firmware. Isso preserva a admissão checada e a reinicialização de fase FM. A carga passa por `requestPatch`, `loadReusable`, o carregador checked do AMY e `verifyReusable`. Os eventos entram na fila do owner MIDI. A edição passa por `sound_edit_runtime.inc`, que usa a captura de osciladores e componentes Juno/FM. FX entram pela fila do runtime e pela configuração de barramento em `fx_state.h`. O boot desabilita bleep, instrumentos padrão, custom, partials, áudio de entrada, sequenciamento multithread e osciladores Karplus-Strong. Echo e reverb iniciam com mix zero e chorus Off. O manifesto registra os valores observados e o inventário de capacidades.

A primeira compilação WASM chegou ao link e expôs dependências do perfil Web em locks de workers e valores de CV. `AMY_WASM_OFFLINE` usa o caminho sem lock no owner único e inicializa CV por meio do caminho de entrada neutra. A mudança de plataforma cabe em dois pontos do AMY. O runtime musical, o editor e os codecs são os mesmos três caminhos que o firmware usa para suas respectivas operações. A opção `-ffp-contract=off` fixa a política de contração dos builds de qualificação, além das opções P4 `-O2 -fno-strict-aliasing`.

O tempo musical do owner vem dos frames solicitados. O AMY deriva seu tempo dos blocos do motor e inclui o aquecimento feito pelo firmware. O cronômetro de parede usado para medir o custo de admissão, edição e transformação fica fora dos checkpoints. O failsafe de carga medido no driver de áudio pertence à saída em tempo real. O runner offline chama o caminho de render do owner.

## Áudio medido localmente

GCC 14.2.0 x86-64 e Emscripten 3.1.69 / Clang 19.1.7 em Node 24.22.3. O download do SDK 4.0.22 via emsdk recebeu HTTP 403 de `storage.googleapis.com`. O build local usou Emscripten dos pacotes oficiais Debian extraídos no workspace. O workflow de qualificação usa a versão 4.0.22 já usada no Pages.

| Cenário | Pico L/R, Int16 | RMS L/R, Int16 | Ataque L/R (frames) | Cauda L/R (frames) |
| --- | ---: | ---: | ---: | ---: |
| Juno isolado | 248 / 248 | 46,13 / 46,13 | 256 / 256 | 7680 / 7680 |
| FM, oito vozes | 2490 / 2490 | 459,66 / 459,66 | 0 / 0 | 3840 / 3840 |
| FM, retrigger e bend | 601 / 601 | 152,73 / 152,73 | 0 / 0 | 5888 / 5888 |
| Juno, sustain e liberação | 248 / 248 | 46,13 / 46,13 | 256 / 256 | 7680 / 7680 |
| FM, Panic com sustain | 536 / 536 | 114,57 / 114,57 | 0 / 0 | 0 / 0 |
| Juno, cutoff a 500 Hz | 218 / 218 | 49,41 / 49,41 | 256 / 256 | 8192 / 8192 |
| FM, ratio do operador 2 | 536 / 536 | 142,30 / 142,30 | 0 / 0 | 6400 / 6400 |
| Troca de Juno para FM | 548 / 548 | 111,96 / 111,96 | 768 / 768 | 6144 / 6144 |
| Juno, chorus Juno I | 303 / 353 | 48,16 / 52,21 | 256 / 256 | 8448 / 6912 |

Os valores da tabela foram iguais nos dois alvos. Erro máximo, RMS da diferença e amostras diferentes foram zero por canal em todos os cenários, sem ajuste de ganho ou alinhamento posterior. A métrica de envelope usa janelas de 256 frames e cruza 10% do maior RMS de janela entre Note On e liberação ou Panic. Uma métrica de zero ataque indica que o primeiro bloco cruzou o limiar. Na troca de patch, o ataque é medido a partir da primeira nota do cenário e a cauda a partir da última liberação. Nenhuma cauda ficou censurada pelo fim da fixture.

O gate exige igualdade discreta e zero erro PCM, que é o valor observado nessa matriz. Para os parâmetros efetivos registrados como float, usa tolerância relativa de 1e-6 e absoluta de 1e-5 para acomodar arredondamento de ponto flutuante. Cada cenário confirma sinal e checkpoints de estado. Cutoff, ratio e chorus mudaram o PCM em ambos os builds em relação à execução com o evento de controle removido. A diferença L/R do chorus é do efeito e aparece igual nos dois alvos. A equivalência observada se aplica à matriz testada e aos compiladores indicados.

## Presets

Os dois alvos codificaram e decodificaram registros V2 do outro alvo por meio de `encodeV2` e `decodeV2` em `user_presets_v2.h`. A validação comparou patch, família, máscara, sequência, nome, valores e bytes recodificados. Também verificou truncamento, alteração com CRC inválido e incompatibilidade de ROM com CRC recalculado. Cutoff, nível e ratio decodificados passaram pela aplicação do editor.

| Patch | Cobertura | CRC |
| --- | --- | --- |
| 4 Juno | Modo esparso, 500,125 Hz e ressonância 1,25 preservados | `043c93c4` |
| 135 FM | Modo compacto, 26 campos admitidos. Nível 57,124 → 57,12, ataque 3,138 → 3,125 ms e ratio 2,125 preservado | `f1a0ce64` |

## Regressões e limites

| Estado | Evidência |
| --- | --- |
| PASS | Native, `ctest --test-dir build/e2/native --output-on-failure`. Factory runtime, PCM do Sound Editor, seletor de algoritmos FM e roteamento MIDI executaram AMY real. O teste do adaptador NVS V2 usa mocks de armazenamento. |
| PASS | WASM real em Node, `python3 labs/p4my-runtime/qualify.py build/e2/native/p4my_runner build/e2/wasm/p4my_runner.js build/e2/evidence`. Lifecycle, validação de argumentos, overflow de Note Off, nove renders e V2 cruzado. |
| PASS | Studio, `npm --prefix tools/amy-studio test`, `node tests/test_html_refs.js` e verificação de catálogo `python3 smk-p4/tests/generate_factory_library.py --check`. 20 testes Node, incluindo mocks de envio e startup. |
| PASS | Studio no Chromium 156, `PORT=3145 node tools/amy-studio/server.js` e `CHROMIUM=/usr/bin/chromium python3 tools/amy-studio/test/browser.py`. WebAudio com WASM versionado SHA-256 `78023d48bec4dd2f1b91ca8b211df896d41b56918bfc2a6cab5b0d11368b2481`. Picos PCM 0 / 1839 / 0 / 1845 / 0 e suspensão 1993 / 0. |
| PASS | Granular Lab, CTest Native 1/1, build WASM real, `worklet_test.mjs` em Node e `equivalence.mjs` com 20 cenários, erro máximo 5,96e-8. O `browser_smoke.mjs` passou no Chromium com AudioWorklet, gravação WAV e MIDI simulado. |
| NOT RUN | Novo runtime em navegador/AudioWorklet. Build local do firmware ESP-IDF e medidas de tempo real no ESP32-P4. |
| MANUAL | Placa, SMK25, DMA/I²S, DAC, áudio analógico e gravação física. |

A [execução inicial do workflow](https://github.com/ovelhaaa/amy/actions/runs/49185402357) passou em Native e WASM com o SDK 4.0.22.

Os resultados qualificam o perfil musical offline. Os domínios de portas físicas, PCM/granular, armazenamento e performance além dos eventos exercitados continuam fora desta matriz. O perfil offline usa alocação host e render sem DMA. A prova de codec cobre V2, com V1/V3/V4 exercitados apenas onde já cobertos pela regressão Native. A API do laboratório usa leituras escalares de PCM para ser independente de ABI.

## Proposta para E2.2

Empacotar o runtime em um AudioWorklet experimental atrás de seleção explícita do perfil P4my e manter um único owner. Expor transferência de blocos em buffers pré-alocados e adaptar 256 frames do motor aos quanta negociados pelo navegador. Medir continuidade e underruns com áudio real, incluindo suspensão, retomada e Panic. Usar o manifesto e os resultados aplicados do runtime para negociar capacidades com o estado transacional do Studio. Comparar as mesmas fixtures com PCM digital do ESP32-P4 e reproduzir as condições de teste antes de declarar paridade com a placa.
