# G3 · Arquitetura granular

A base é a ponta auditada da G2, `b4bf75710423060b6c42739861306f99642d92d7`, com os PRs #49–#52 empilhados. O G3 segue o alvo P4my ESP32-P4. O SMK-S3 descrito em `specs.md` é a outra aplicação do repositório.

`granular_engine.h/.cpp` implementa GRAIN em C++17. Native, WASM e ESP32-P4 compilam o mesmo fonte. O motor recebe a `sample::View` PCM16 mono ou estéreo da G2, de 8 a 96 kHz, com até 2.880.000 frames. Toda a leitura chega a esse buffer pela mesma visão imutável. O chamador conserva o PCM até o próximo `bind`. A troca interrompe as leituras antigas e o render termina o nível anterior com uma rampa escalar de 3 ms.

O pool tem limite lógico de 8/16/32/64 grãos no laboratório e até 32 no binário embarcado. O perfil P4 atual habilita 16 grãos e quatro emitters. Cada grão captura janela, interpolação, direção, região, fase e panorama. O emitter retém identidade de nota, velocity, envelope, agendamento, bend e sustain. Panic limpa emitters, sustain e grãos imediatamente e faz a saída anterior decair em 3 ms. O motor não aloca, bloqueia, registra logs ou copia o PCM no render.

O roteador seleciona AMY, PCM_SAMPLE ou GRANULAR no mesmo pipeline estéreo. As transições usam as rampas e gerações do Audio Owner. Harmony, Quantizer, Chord Assist, Pads, Arp, Sequencer, sustain e clock continuam no Runtime. O worker continua proprietário do SampleStore. A admissão granular reserva espaço para o grupo inteiro. O controle serial é opt-in e o engine inicial continua AMY. A ligação à Guition permanece de bancada, com a fiação já documentada na G2.

CLOUD e PULSE ficam como direções de produto. Play/Hold do laboratório podem sustentar drones pelo próprio GRAIN. Veja [scheduler](G3_GRAIN_SCHEDULER.md), [energia](G3_WINDOWS_AND_ENERGY.md) e [qualificação](G3_HARDWARE_QUALIFICATION.md).

## Referências conceituais

Os controles de Size, Density, Position e Texture em Clouds ajudam a separar tempo, posição e envelope de cada grão. Beads distingue controle de disparos e congelamento da fonte. O modo Fixed de lemondrop demonstra como buscar uma região do sample enquanto se toca cromaticamente. A implementação e as fontes de áudio deste projeto são próprias, com reutilização dos leitores e envelopes internos do P4my.

- [Manual de Clouds](https://pichenettes.github.io/mutable-instruments-documentation/modules/clouds/manual/)
- [Manual de Beads](https://pichenettes.github.io/mutable-instruments-documentation/modules/beads/manual/)
- [Guia de lemondrop](https://1010music.com/wp-content/uploads/2022/01/Nanobox-Lemondrop-Quick-Start-Guide-Jan-2022.pdf#page=4)
