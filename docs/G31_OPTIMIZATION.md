# G3.1 · Custo e limites

O motor mantém buffers fixos, SampleStore imutável, ownership pelo Audio Owner e teto de 16 grãos no perfil de bancada. O mesmo teto pode representar 4 grãos no drone G3 e 13 na G3.1. A ocupação real, duração de bloco e modo de pitch precisam acompanhar qualquer medição de custo. Pitch contínuo usa coeficientes por emitter a cada 32 frames. A janela Pluck usa multiplicações. Smooth Wrap só lê as extremidades dentro do trecho de junção. Double e a busca linear limitada do pool preservam a arquitetura G3.

`comparisons.py --baseline` gera workloads pareados com 1, 2, 4 e 8 notas, pools 8–64, fontes mono/estéreo, linear/Hermite e diferentes pressões. Os tempos são do próprio bloco DSP, sem parsing ou escrita. Os percentis e o máximo incluem agendamento do host. `equivalence.json` separa medições Native e WASM em Node com blocos de até 256 frames. A matriz de energia não é um benchmark de duração.

As somas de ocupação e os relógios acumulados são de 64 bits. O limite de heap do WASM permanece 32 MiB. O custo na placa precisa ser medido com ESP32-P4 físico, inclusive acesso a PSRAM, budget de 5,333 ms do pipeline, caudas do AMY, LVGL, USB e SD. Nenhuma representação de fase foi substituída por hipótese.
