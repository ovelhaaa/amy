# G3 · Scheduler de grãos

Cada emitter mantém uma fase de contagem regressiva. A cada frame a fase diminui por densidade suavizada dividida pela taxa de saída. Ao cruzar zero, processa exatamente uma tentativa e soma o próximo intervalo à fase. A primeira tentativa ocorre no primeiro frame da nota. O relógio independe do bloco e o erro fracionário fica na fase.

| Modo | Distribuição do intervalo em ciclos |
| --- | --- |
| Regular | 1 |
| Random | Uniforme entre 0,125 e 1,875 |
| Jitter | 1 ± 0,875 × Jitter, uniforme e simétrica |

A média é um ciclo nos três modos. Density vai de 0,5 a 80 Hz por emitter. O intervalo mínimo a 8 kHz equivale a 12,5 frames. Há no máximo oito tentativas por frame e uma busca linear de comprimento máximo igual ao pool por tentativa. A ordem de visita rotaciona. Não se acumulam tentativas descartadas. O gerador xorshift32 usa seed explícito e converte os 24 bits altos em uniforme binário. Seed zero usa o estado um.

Cada emitter pode ocupar `pool / emitters configurados`. Assentos reservados a notas futuras podem ficar ociosos quando se toca sozinho no perfil polifônico. O perfil de um emitter usa todo o pool. O contador de descartes inclui quota individual e lotação. O contador de saturação exige ocupação global igual à capacidade.

Note Off ou liberação de sustain interrompe o agendamento desse emitter. Os grãos em curso terminam com sua janela e o release do emitter. Quando falta um slot para uma nova nota, o motor pode reutilizar um emitter em release. Seleciona o de menor envelope e conserva a contribuição estéreo anterior com uma rampa de 3 ms. Identidades anteriores deixam de afetar a nota nova. Emissores sustentados conservam seu lugar.
