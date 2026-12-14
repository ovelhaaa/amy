# P4my Runtime Lab

Qualificação offline da implementação musical de `smk-p4/components/amy_runtime`. O perfil usa o motor reutilizável de oito vozes, catálogo factory completo admitido, Sound Library, Sound Editor e Harmony. Native e WASM compilam as mesmas fontes de síntese selecionadas pelo componente ESP-IDF.

## Reprodução

Da raiz do repositório, com CMake, GCC ou Clang, Python 3, Node 24 e Emscripten ativos no PATH. O CI seleciona Emscripten 4.0.22.

```sh
cmake -S labs/p4my-runtime -B build/e2/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/e2/native -j 2
ctest --test-dir build/e2/native --output-on-failure

emcmake cmake -S labs/p4my-runtime -B build/e2/wasm -DCMAKE_BUILD_TYPE=Release
cmake --build build/e2/wasm -j 2
python3 labs/p4my-runtime/qualify.py \
  build/e2/native/p4my_runner build/e2/wasm/p4my_runner.js build/e2/evidence
```

`build/e2/evidence` recebe inventário e manifesto de build, registros V2, eventos de entrada, estados por bloco, PCM estéreo intercalado Int16 little-endian e métricas por canal. O workflow preserva também os comandos efetivos de compilação. Para repetir um render individual, use `p4my_runner render EVENTOS PCM ESTADO`, ou prefixe com `node` e use `p4my_runner.js`. O arquivo de eventos começa com a contagem de blocos. Cada linha contém `bloco operação a b c valor` com zeros nos campos ociosos. O JSON de fixtures e a conversão em `qualify.py` são a fonte dos cenários.

## API experimental

[offline.h](offline.h) define funções C com argumentos e resultados escalares, compiladas também como exports WASM `_p4my_*`. O executável WASM atual usa o carregador Node para facilitar leitura e escrita de fixtures. A interface serve a uma única instância por processo ou módulo, com um único chamador responsável pela ordem das chamadas.

| Operação | Contrato |
| --- | --- |
| `begin`, `end` | Uma sessão por vez. `begin` inicializa o patch inicial do firmware. Uma nova sessão recria o owner e reinicia o relógio e o gerador de ruído interno pelo boot AMY. |
| `profile`, `patch` | Consultas ativas também fora de uma sessão. Enumeração por índice começa em zero. IDs de família são FM 0 e Juno/subtrativo 1. A reserva é de oito osciladores por voz. O custo do patch consultado pode ser menor. Campo ou índice inválido retorna −1. |
| `load` | ID ROM admitido. Executa sincronamente o pedido, reconstrução e verificação do firmware. A mudança usa as regras de Panic e invalidação de filas do runtime. |
| `note_on`, `note_off`, `sustain`, `bend` | Canal 0–15, nota e velocidade 0–127, sustain 0 ou 1, bend −8192 a 8191. Note On com velocidade zero é Note Off. As operações entram na fila que alimenta o owner MIDI. O retorno confirma publicação, e a admissão de voz é decidida pelo runtime. |
| `panic` | Executa Panic global no relógio corrente, limpa o ownership e invalida eventos anteriores. |
| `override`, `effective` | IDs de `sound_edit.h`. Subconjunto experimental com cutoff (0, Hz), níveis FM (4–9, %) e ratios FM (10–15). A disponibilidade vem da captura após materialização. O domínio vem de `edit::valid`. Aplica via mailbox e confere o pedido publicado pelo editor. `effective` devolve o valor aplicado do editor ou NaN. |
| `chorus` | Modo de `fx::ChorusMode` (0–5), com profundidade da configuração corrente, via fila de FX. O cenário testado usa Juno I (2). |
| `render`, `sample` | Renderiza 256 frames de 48 kHz por vez. Leia 512 amostras numeradas, intercaladas L/R, como valores Int16 em Int32. `sample` retorna INT32_MIN fora do intervalo ou sem bloco válido. |

Os códigos são OK (0), BAD_STATE (1), BAD_ARGUMENT (2), UNSUPPORTED (3), QUEUE_FULL (4) e ENGINE_ERROR (5). Perder Note Off ou sustain por fila cheia invalida a fonte MIDI, preservando a política de prevenção de notas presas. Comandos síncronos de patch, edição, FX e Panic chamam o owner no timestamp corrente. Aplique-os entre blocos. Enfileire as notas do novo timbre depois da carga. Falha de reconstrução exige encerrar e reiniciar a sessão.

O relógio do owner usa `floor(frames * 1000 / 48000)`. O AMY mantém seu próprio contador de blocos, incluindo os blocos de aquecimento do boot e da troca de patch. O runner observa apenas os blocos solicitados. Os tempos de diagnóstico de parede ficam fora do trace comparado.

Os comandos `encode PATCH REGISTRO` e `decode PATCH REGISTRO` exercitam o codec V2 real para as fixtures 4 e 135. Os registros de 160 bytes são artefatos da prova de conceito. Consulte o [relatório E2.1](../../tools/amy-studio/docs/STUDIO_E2_1_REPORT.md) para os resultados e o escopo de integração.
