# G1 — Roteador de motores

A PR #50 continuava em rascunho no commit `19c3f668`, empilhada sobre a
G0 (#49). A consulta de revisões e de comentários inline da PR #50 retornou
listas vazias. O checkout do splash divergiu antes da linha de Harmonic
Pads e permanece independente. O produto ESP32-S3 de `specs.md` continua
com sua configuração. O pedido da G1 usa o standalone ESP32-P4.

`Runtime` continua proprietário de AMY, Harmony, quantização, grupos,
sustain, Arp, pads e sequenciador. O ponto de adaptação é `note()/tune()`
depois da admissão de grupos. O render marca o limite de bloco depois
do serviço de tempo e transportes. O adaptador AMY é o caminho atual de
eventos, render e ganho master do próprio `Runtime`. O caminho PCM
usa as notas emitidas pelo mesmo runtime e entrega PCM16 estéreo ao
mesmo `UnifiedOutput` e ao mesmo handoff do PCM5102.

Uma troca para PCM exige um sample publicado. O pedido rejeitado
não cancela notas nem altera o preset. O roteador aplica rampas de
128 frames (2,67 ms) no final do bloco antigo e início do novo. No
limite entre ambos, o Audio Owner cancela a propriedade das notas
anteriores, avança as duas gerações das mailboxes musicais e confirma
o novo engine no snapshot. A barreira do `UnifiedOutput` continua
podendo interpolar o último PCM entregue se houver fila pendente.
A duração das rampas é uma constante local de configuração do roteador.

Somente o engine selecionado produz áudio. As configurações de patch,
FX, Harmony e BPM continuam no Runtime. A troca libera notas e latches,
interrompe as notas pendentes do sequenciador e mantém a configuração do
Arp. Active/Requested/Transition, geração, identidade e razão de leitura
são publicados pelo Audio Owner. Note Off de toques/pads mantém seus
tokens. Para USB, a geração descarta eventos já enfileirados e a tabela
de rotas é limpa. O protocolo MIDI não permite distinguir um Note Off
físico atrasado de outro da mesma tecla após novo Note On no mesmo canal.

O caminho ativo do AMY mantém o processamento das caudas. Durante PCM,
o render e as caudas do AMY deixam de avançar. A retomada passa pela
rampa de entrada. Medir a transição com FX longos na bancada antes de
qualificar seu comportamento musical.

O perfil `guition-editor-8-bench-sample-g1` habilita o código. As imagens
G0.1 e bench padrão continuam com o gate G1 desligado. AMY permanece no
core existente, sem patch em `src/`.
