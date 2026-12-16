# E2.2 — P4my Live Lab

Base `main` em `e7858e3b`, após a integração da E2.1 pelo PR #64. O Live Lab usa o perfil P4 `guition-editor-8` e a saída estéreo de 48 kHz, com blocos de 256 frames, oito vozes, 64 osciladores e 229 patches admitidos entre as 256 entradas FM/Juno da biblioteca ROM. A especificação histórica do SMK-S3 sugere começar em 128 frames. Para esta qualificação vale o bloco de 256 do perfil P4, de acordo com a E2.1 e o pedido da E2.2.

## Arquitetura e segurança de áudio

```text
Teclado virtual, QWERTY e Web MIDI
                 ↓ comandos tipados
Worker dedicado → P4my/AMY WASM → blocos PCM por MessagePort
                                        ↓
                             FIFO do AudioWorklet
                                        ↓
                          saída estéreo de 48 kHz
```

O Worker é dono único da instância. Compila e usa o mesmo `amy_runtime.cpp`, `Runtime::apply/loadPendingPatch/render`, editor de `sound_edit_runtime.inc`, mailbox de FX, catálogo `factory_supported.inc` e DSP AMY usados na E2.1. A adaptação vive em `labs/p4my-runtime`. A ABI experimental acrescenta nomes de patches, geração, leitura de delay, restauração seletiva de overrides e eventos CC encaminhados à lógica USB musical do P4. O núcleo AMY, o firmware, o backend existente do Studio e os codecs V2 seguem pelas fontes preexistentes.

O alvo do Worker é um reator WASM standalone, produzido pelo Emscripten 4.0.22 com `AMY_OFFLINE_WASM`, filesystem desativado, 32 MiB de memória linear fixa e 1 MiB de stack. O host fornece relógio e uma implementação limitada de descritores WASI para diagnósticos libc. Os hooks opcionais de transferência e MIDI JS do AMY não estão instalados nesse host. O frontend valida SHA-256 do WASM e o Worker valida ABI, perfil e identidade antes de emitir PCM. A inicialização verifica a taxa real do AudioContext e falha se ela divergir de 48000 Hz.

Renderizar direto no AudioWorklet economizaria buffers, mas colocaria blocos de 256 e materialização de patches no prazo observado de 2,667 ms do quantum de 128. Preparar uma segunda instância permitiria trocas antecipadas ao custo de memória e sincronização de estado de editor, notas e efeitos. A implementação usa um Worker e oito blocos reutilizáveis de 1 KiB, transferidos de volta ao produtor ao esvaziar cada slot. Esse crédito limita o total em trânsito e no FIFO a 2048 frames. O callback apenas consome slots, converte cada canal com `sample / 32768`, mede picos e publica contadores em baixa frequência. O código do callback reutiliza seus objetos auxiliares. A entrega de mensagens continua sujeita ao agendamento e ao custo interno do navegador. O adaptador usa o comprimento real das saídas.

Após esvaziamento imprevisto, o Worklet completa o quantum com zeros, contabiliza frames ausentes e reabastece o FIFO antes de voltar ao sinal. Um segundo contínuo sem dados depois do underrun causa erro observável. Violação de sequência ou overrun causa silêncio seguro e encerra a sessão. A aplicação também desconecta a saída e termina o Worker se o Worklet ou Worker falhar. O encerramento tem um prazo para a liberação do AudioContext pelo navegador. A recuperação foi exercitada com uma falha do processador e com uma liberação de contexto deliberadamente bloqueada pelo harness. A linear memory fixa cobre o heap do WASM. O heap de JavaScript e as alocações internas do navegador ficam fora dessa medição.

## Comandos, patches e read-back

Cada comando leva sequência, geração de transporte, tipo e argumentos validados. Há até 128 comandos aguardando no frontend e um lote em trânsito de até 16. Sob pressão, a fila dá preferência a All Notes Off/All Sound Off, Note Off, sustain off e Note On, nessa ordem. Uma liberação que não puder entrar aciona Panic e conta o descarte. Os comandos mantidos preservam a ordem. Panic e seleção de patch usam uma barreira de geração. O Worker rejeita comandos obsoletos e o Worklet recicla o PCM da geração anterior.

Uma troca de patch ou Panic silencia a saída, limpa notas e sustain, invalida PCM pendente e volta a habilitar o ganho aos poucos após o Worker aplicar o comando e o Worklet começar a consumir a nova geração. A breve pausa na troca é intencional e pode ser audível. A interface só anuncia **Ativo** após essas duas confirmações. Suspensão, perda de foco, canal/dispositivo MIDI alterado ou desconectado limpam notas. A retomada mantém o mesmo runtime e o patch aplicado, sem reproduzir teclas mantidas antes da interrupção. Stop/Start reabre o patch factory solicitado. O teclado guarda a nota original de cada tecla enquanto ela está pressionada, inclusive durante mudança de oitava.

Web MIDI usa apenas mensagens de canal para notas, sustain CC64, pitch bend, modulação CC1 e liberação CC120/123. O runtime P4 trata as duas últimas como liberação imediata do canal. A seleção acompanha o ID de entrada do navegador. Se o sistema atribuir um ID diferente após reconectar, selecione a nova entrada. O monitor mostra bytes, canal, tipo e timestamp recebido. O teste automatizado injeta mensagens nessa fronteira.

A UI apresenta patch solicitado/aplicado, estado pendente ou rejeitado, família, revisões, geração, notas e valores efetivos. O ACK de edição confirma a recepção e o processamento pelo runtime. O tempo DSP do delay pode continuar transitando após o ACK, o que aparece no read-back separado. A confirmação de eventos de performance é de processamento, com contagem agregada real de notas. O laboratório não expõe read-back individual de alocação de cada nota ou valor efetivo de bend/modulação. Os controles de cutoff e FM dependem da capacidade publicada pelo patch. Os dois controles FM apontam ao operador 2, índice interno 1. **Original** remove só o override escolhido. As provas V2 existentes permanecem offline. Snapshot experimental, importação física e persistência ficam fora desta entrega.

## PCM e desempenho medidos

| Percurso, Windows x64 | Resultado |
| --- | --- |
| Native GCC/MinGW 14.2.0 × runner Emscripten 4.0.22 | Dez fixtures com pico e RMS da diferença de 0 LSB. Registros V2 idênticos; CRC inválido e ROM incompatível rejeitados. |
| Chromium 159.0.8154.6 × Native | Dez fixtures, 427.008 frames estéreo no total. Pico da diferença e RMS da diferença de 0 LSB por canal. Comprimento, ordem temporal, estados de controle e canais verificados. |
| Conversão isolada | Quanta de 1, 64, 127, 128, 129, 255, 256, 257, 511 e 1024, incluindo PCM assimétrico e os extremos Int16. |
| Chromium ao vivo | Quantum 128 e contexto de 48000 Hz. Sinal estéreo de Juno e FM, oito vozes, sustain, Panic, bend e read-back das edições. Testes de foco, oitava, suspensão, retomada, Stop/Start, congestionamento, geração antiga, MIDI simulado e falha injetada aprovados. |

A comparação no Chromium usa o WASM real e o `process()` do Worklet de produção em `OfflineAudioContext`. O harness substitui o emissor de pacotes nesse teste para puxar com relógio offline. A estabilidade abaixo é uma execução independente em AudioContext ao vivo com Worker, Worklet e as duas filas reais. Os cenários de cutoff, ratio e echo exercitam os mesmos deltas de áudio da E2.1. Os limites Native/WASM originais foram mantidos.

O reteste ao vivo passou em 305,17 s de relógio do áudio. Os 790 ciclos de acordes de oito notas apresentaram sinal estéreo. Houve 50 trocas de patch solicitadas durante o ensaio, edições simultâneas com delay e pitch bend e 4.325 descartes contabilizados nas rajadas de comandos de teste. A memória linear permaneceu em 32 MiB. Underruns, frames ausentes, overruns, clipping e OOM ficaram em zero.

| Worker | Primeira amostra | Reteste aprovado |
| --- | ---: | ---: |
| Render médio | 0,105 ms | 0,098 ms |
| Render P95 | 0,25 ms | 0,25 ms |
| Render P99 | 0,35 ms | 0,35 ms |
| Render máximo | 13,10 ms | 1,10 ms |
| Materialização máxima | 2,80 ms | 2,20 ms |

Os percentis são limites superiores dos buckets de 0,05 ms até 10 ms. Na primeira amostra, o FIFO manteve a alimentação mesmo com um render acima dos orçamentos de 2,667 ms por quantum e 5,333 ms por bloco. Essa amostra registrou requisições de favicon ausente no harness. O reteste com favicon embutido passou com console limpo.

O máximo teórico do FIFO é 42,67 ms. O backend do Chromium informou `baseLatency` de 10,67 ms no reteste. São componentes estimados do caminho, sem MIDI USB, saída física ou captura de loopback. O custo medido do Worker equivaleu a aproximadamente 2% da duração de um bloco. O orçamento do callback do Worklet é separado. A instrumentação não mede a duração do callback ou deadlines do driver de áudio.

## Proveniência e publicação

Cada qualificação grava seu próprio `run.json`. O ponteiro atômico `current.json` identifica a execução mais recente. Apenas o manifesto dessa execução pode registrar `passed`. Uma execução interrompida permanece `running` ou `failed`. O runner verifica escrita, flush e fechamento do PCM. CMake atualiza HEAD, SHA-256 dos insumos C/C++, flags e ROM durante o build incremental. O manifesto browser também contém o hash do WASM e as capacidades reais. Um mesmo diretório de assets com nome derivado do conteúdo reúne JS, CSS, WASM e manifesto.

O workflow Pages monta `/amy/p4my-runtime/` no artefato, roda o smoke com os arquivos montados e preserva os endereços do Studio e do Granular Lab. Após o deploy de produção, testa o hash e MIME do WASM e roda o smoke Chromium contra a URL pública. Playback funciona sem SharedArrayBuffer e sem cross-origin isolation. O índice aponta a uma geração de assets completa. Em caso de HTML antigo em cache durante um deploy, recarregar a página carrega o índice atual. O PR independente não aciona o deploy de produção.

## Validação

| Status | Comando e evidência local |
| --- | --- |
| PASS | `cmake --build build/native --parallel 8` e `ctest --test-dir build/native --output-on-failure`, quatro testes P4/NVS. `python smk-p4/tests/generate_factory_library.py --check` validou o catálogo. |
| PASS | `cmake --build build/wasm --parallel 8` com Emscripten, e `node labs/p4my-runtime/qualify.mjs build/native/p4my_offline.exe build/wasm/p4my_offline.js build/results`. |
| PASS | `node --test labs/p4my-runtime/test/transport.test.mjs`, quatro casos de PCM, falha do Worklet, prioridade e ownership. `node labs/p4my-runtime/test/qualifier.mjs build/native/p4my_offline.exe build/wasm/p4my_offline.js build/qualifier-check` interrompeu uma execução após uma aprovação anterior e confirmou que ela permaneceu como execução atual inconclusiva. A revisão do manifesto foi conferida após rebuild incremental. |
| PASS | `node labs/p4my-runtime/stage.mjs build/wasm/p4my_browser.wasm build/smoke/amy/p4my-runtime` e `python labs/p4my-runtime/browser_test.py build/smoke --reference <diretório da execução Native/WASM>`. |
| PASS | `python labs/p4my-runtime/browser_test.py build/site --soak 305 --soak-only --report build/soak-final.json`. Medição em AudioContext ao vivo, com os resultados acima. |
| PASS | `npm --prefix tools/amy-studio test`, `node tests/test_html_refs.js`, `make deploy-web TARGET= PYTHON=python` via Git Bash e `python tools/amy-studio/test/browser.py` com a cópia montada como no Pages. O ROM JS local foi regenerado em LF para a comparação do Studio no Windows, sem alteração de conteúdo versionado. |
| PASS | Granular Native CTest 1/1, `python labs/granular/build_web.py build/granular-web`, `node labs/granular/worklet_test.mjs build/granular-web/grain.wasm` e `node labs/granular/equivalence.mjs build/granular/grain_native.exe build/granular-web/grain.wasm build/granular-equivalence.json`. Vinte cenários com erro máximo 0,001274. |
| PASS | `pio run -d smk-p4 -e guition-editor-8` e `python smk-p4/tests/check_blueprint_build.py --voices 8 --sound-library --unified-engine --harmony --full-factory --sound-editor --environment guition-editor-8`. ESP-IDF 5.5.2, RAM estática 75.088 bytes e Flash 1.581.640 bytes reportados pelo build. |
| NOT RUN | Deploy de produção a partir deste PR. O teste remoto de implantação roda após a integração em main. |
| MANUAL | SMK25 via USB, loopback de latência e equivalência física de áudio com ESP32-P4 e PCM5102A. |

Para audição, siga o [README do laboratório](../../../labs/p4my-runtime/README.md). Para repetir a estabilidade, execute `python labs/p4my-runtime/browser_test.py build/smoke --soak 305 --soak-only --report build/browser-soak.json` com Chromium disponível por Playwright ou `CHROMIUM` indicando o executável. A fiação, o VBUS, o DAC e o display do firmware seguem pelas configurações existentes. O navegador usa o dispositivo de áudio do computador.

## E2.3

Medir latência USB MIDI → line out por loopback com o SMK25 e obter o perfil de jitter em mais de uma máquina. Em seguida, experimentar quatro a seis blocos de crédito e comparar latência, underruns e pior caso com os oito blocos desta etapa. Usar esses dados para decidir a integração ao Studio e qualificar troca de patch durante performance. Reaproveitar o contrato de comandos e read-back do laboratório para a futura portabilidade de snapshots.
