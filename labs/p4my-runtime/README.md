# P4my Runtime Lab

A E2.1 executa o runtime musical do ESP32-P4 em renderização offline. O laboratório usa o perfil `guition-editor-8`, com 48 kHz, blocos de 256 frames, estéreo, oito vozes e orçamento de oito osciladores por voz. O alvo WASM deste laboratório roda em Node.js. Veja o [relatório de qualificação](../../tools/amy-studio/docs/STUDIO_E2_1_REPORT.md).

## Compilar e executar

Na raiz do repositório, com CMake 3.20+, GCC ou Clang, Node.js 24 e Emscripten 4.0.22 ativo:

```sh
cmake -S labs/p4my-runtime -B build/p4my-native -DCMAKE_BUILD_TYPE=Release
cmake --build build/p4my-native --parallel
ctest --test-dir build/p4my-native --output-on-failure
emcmake cmake -S labs/p4my-runtime -B build/p4my-wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build/p4my-wasm --parallel
node labs/p4my-runtime/qualify.mjs build/p4my-native/p4my_offline build/p4my-wasm/p4my_offline.js build/p4my-results
```

No Windows, use GCC/MinGW e Ninja (`-G Ninja` nas duas configurações) e acrescente `.exe` ao executável Native. O runner aceita `manifest`, `check`, `render EVENTS PCM` e `encode/decode juno|fm RECORD`. Para chamar o runner WASM, use `node build/p4my-wasm/p4my_offline.js` seguido pelos mesmos argumentos. O qualificador materializa os eventos de `fixtures.json` em arquivos de texto com o número total de blocos e uma linha por evento (`bloco operação argumentos`). A numeração começa em zero. Eventos no mesmo bloco preservam a ordem do arquivo.

Abra `current.json` no diretório de resultados e consulte o manifesto de execução indicado nele. Uma aprovação tem status `passed` no `run.json` da execução atual. O diretório `runs/<id>/` guarda os manifestos dos builds, registros V2, eventos, estados por bloco, PCM estéreo Int16 little-endian e `equivalence.json`. Uma interrupção abrupta pode deixar o status `running`. Cada fixture começa em um processo novo. O PCM é obtido de `Runtime::render()`, antes do transporte I²S. Cada build atualiza automaticamente o HEAD e o SHA-256 dos insumos C/C++ no cabeçalho de identidade.

## Contrato experimental

A interface C está em [api.h](api.h). Códigos e IDs usam inteiros fixos de 32 bits. Há uma única instância por processo ou instância WASM. O dono chama `p4my_begin()`, consulta o perfil e o catálogo, executa comandos em fronteiras de bloco, renderiza e chama `p4my_end()`. Carregar patches pode alocar. Chamadas concorrentes ou em callback de áudio ficam fora deste contrato.

| Operação | Semântica |
| --- | --- |
| `profile`, `patch_id`, `patch_family`, `patch_editable` | Disponíveis antes de inicializar. Famílias 0 = FM e 1 = Juno. Índices partem de zero. Consultas de catálogo inválidas retornam -1. |
| `load` | Materialização verificada pelo runtime. Usa a máscara de preservação padrão do P4my. Trocar de patch invalida notas em andamento. |
| `event` | Canal 0–15, nota 0–127 e velocidade 0–127. Velocidade 0 equivale a Note Off. Pedal aceita 0 ou 1. Bend aceita −8192 a +8191. Panic é global. |
| `override`, `effective` | IDs e domínios seguem o contrato do Sound Editor. A API `parameter_*` publica descritores, disponibilidade, valor original e override. `effective` lê o estado aplicado pelo editor. |
| `echo` | Delay livre com tempo em ms, feedback e mix. Aplica a validação e a transição de delay do runtime. |
| `render` | Escreve 512 amostras Int16 na memória do chamador. Os 256 frames retornados avançam o relógio de eventos. |
| `state`, `build_info` | Estado discreto e identidade do build. `build_info` exige runtime ativo e copia JSON terminado em NUL para a memória do chamador. |
| `encode_probe`, `decode_probe` | Exercitam os dois vetores V2 de 160 bytes. O decoder valida todos os valores esperados, incluindo a quantização do FM. |

`P4MY_OK` vale 0. Os erros distinguem estado do lifecycle, argumento inválido, recurso indisponível, falha do engine, falta de capacidade de fila e registro V2 rejeitado. Ponteiros da ABI C indicam buffers temporários do chamador e não são serializados. Os formatos de intercâmbio da prova são JSON, PCM little-endian e os bytes V2 produzidos pelo codec existente.

No renderer de fixtures, `state` ordena patch, família, situação do patch, notas ativas, sustain, revisão do editor, revisão de FX, amostras saturadas no engine e OOM. `effective` ordena cutoff, nível e ratio, com `null` para um parâmetro indisponível. Os índices de eventos e medições de envelope usam blocos de 5,333 ms.


## P4my Live Lab

A E2.2 usa o alvo `p4my_browser.wasm` e mantém o runner Node para as regressões offline. Depois de compilar o build WASM acima:

```sh
node labs/p4my-runtime/stage.mjs build/p4my-wasm/p4my_browser.wasm build/live-site/amy/p4my-runtime
python -m http.server 8080 --bind 127.0.0.1 --directory build/live-site
```

Abra [P4my Live Lab](http://localhost:8080/amy/p4my-runtime/) em Chromium. Clique em **Start Audio** e aguarde **Ativo**. Toque pelo teclado virtual ou pelas teclas indicadas, escolha um patch Juno e selecione Cutoff no Parameter Inspector. Varra o controle durante uma nota. Repita com o patch FM #128 usando ratio ou nível do operador 2. Use o grupo delay para consultar e alterar os três controles de sessão. Confira os valores solicitados e o read-back e use **Original** para restaurar um parâmetro do patch. A leitura de Delay Time acompanha a transição do runtime. **Panic** e Esc limpam notas e sustain. **Stop Audio** encerra a sessão. Start posterior carrega o patch selecionado de fábrica.

Para Web MIDI, conecte o teclado ao computador, clique em **Ativar Web MIDI**, conceda acesso e selecione dispositivo e canal ou Omni. Toque oito notas, solte-as com sustain ativo e desligue sustain. Use pitch bend e observe as mensagens no monitor. Desconecte com uma tecla pressionada e confirme que a indicação de notas cai a zero. Reconecte e toque uma nova nota sem reiniciar a página. O teste físico do SMK25, a latência ponta a ponta e a comparação com o ESP32-P4 ficam pendentes.

O navegador requer HTTPS ou localhost e um contexto de 48000 Hz. O GitHub Pages recebe os mesmos arquivos gerados por `stage.mjs`. Veja o [relatório E2.2](../../tools/amy-studio/docs/STUDIO_E2_2_REPORT.md) para arquitetura, métricas e qualificação.

## Audio Performance

O perfil é selecionado com o áudio parado e persistido neste navegador. **Usar Safe** restaura o perfil de referência. **Exportar JSON** salva a última leitura da sessão, incluindo manifesto, configuração, ocupação, clocks e latências reportadas pelo navegador. As capacidades de Performance, Balanced, Relaxed e Safe são 512, 1024, 1536 e 2048 frames a 48 kHz. O contexto precisa negociar 48 kHz. Os perfis menores estão disponíveis para avaliação experimental. Se houver interrupções recorrentes, pare o áudio e use um perfil com mais blocos.

Com os assets montados em `build/live-site/amy/p4my-runtime` e Playwright instalado, execute a comparação no Chromium:

```sh
python labs/p4my-runtime/benchmark.py build/live-site build/e23-benchmark --response-cycles 35 --duration 305 --contention
```

Use `--profile safe` para restringir o ensaio, `--scenario mixed|basic|edits|pressure|patch` e `--family both|fm|juno` para selecionar a carga, `--pressure N` para definir o tamanho da rajada e `--velocity N` para calibrar a margem dos acordes. Defina `CHROMIUM` com o caminho do executável se o Playwright não tiver Chromium instalado. `--reference` aponta para a pasta `runs/<id>` do qualificador Native/WASM para verificar PCM. A matriz escreve `current.json`, um `comparison.json` por execução e relatórios por perfil e cenário. Confira o status da execução atual antes de interpretar os resultados. Para a metodologia de relógios, procedimento com SMK25 e resultados, veja o [relatório E2.3](../../tools/amy-studio/docs/STUDIO_E2_3_REPORT.md).

## Contrato e ganho da E2.4

Veja o [contrato de descoberta e readback](../../tools/amy-studio/docs/PARAMETER_CONTRACT.md), a [cobertura por família](../../tools/amy-studio/docs/PARAMETER_COVERAGE.md) e a [reprodução de saturação](../../tools/amy-studio/docs/GAIN_QUALIFICATION.md).
