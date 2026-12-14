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

O diretório de resultados recebe os dois manifestos, os registros V2, os eventos, os estados por bloco, o PCM estéreo intercalado em Int16 little-endian e `equivalence.json`. O PCM está no ponto de saída de `Runtime::render()`, antes do transporte I²S e da etapa DMA. Cada fixture começa em um processo novo. Para acompanhar outra revisão, repita a configuração CMake antes de compilar. O manifesto registra o HEAD na configuração.

## Contrato experimental

A interface C está em [api.h](api.h). Códigos e IDs usam inteiros fixos de 32 bits. Há uma única instância por processo ou instância WASM. O dono chama `p4my_begin()`, consulta o perfil e o catálogo, executa comandos em fronteiras de bloco, renderiza e chama `p4my_end()`. Carregar patches pode alocar. Chamadas concorrentes ou em callback de áudio ficam fora deste contrato.

| Operação | Semântica |
| --- | --- |
| `profile`, `patch_id`, `patch_family`, `patch_editable` | Disponíveis antes de inicializar. Famílias 0 = FM e 1 = Juno. Índices partem de zero. Consultas de catálogo inválidas retornam -1. |
| `load` | Materialização verificada pelo runtime. Usa a máscara de preservação padrão do P4my. Trocar de patch invalida notas em andamento. |
| `event` | Canal 0–15, nota 0–127 e velocidade 0–127. Velocidade 0 equivale a Note Off. Pedal aceita 0 ou 1. Bend aceita −8192 a +8191. Panic é global. |
| `override`, `effective` | Cutoff Juno em Hz e nível ou ratio do operador FM de índice 1. IDs e domínio são os do sound editor. `effective` lê o estado aplicado pelo editor. |
| `echo` | Delay livre com tempo em ms, feedback e mix. Aplica a validação e a transição de delay do runtime. |
| `render` | Escreve 512 amostras Int16 na memória do chamador. Os 256 frames retornados avançam o relógio de eventos. |
| `state`, `build_info` | Estado discreto e identidade do build. `build_info` exige runtime ativo e copia JSON terminado em NUL para a memória do chamador. |
| `encode_probe`, `decode_probe` | Exercitam os dois vetores V2 de 160 bytes. O decoder valida todos os valores esperados, incluindo a quantização do FM. |

`P4MY_OK` vale 0. Os erros distinguem estado do lifecycle, argumento inválido, recurso indisponível, falha do engine, falta de capacidade de fila e registro V2 rejeitado. Ponteiros da ABI C indicam buffers temporários do chamador e não são serializados. Os formatos de intercâmbio da prova são JSON, PCM little-endian e os bytes V2 produzidos pelo codec existente.

No renderer de fixtures, `state` ordena patch, família, situação do patch, notas ativas, sustain, revisão do editor, revisão de FX, amostras saturadas no engine e OOM. `effective` ordena cutoff, nível e ratio, com `null` para um parâmetro indisponível. Os índices de eventos e medições de envelope usam blocos de 5,333 ms.
