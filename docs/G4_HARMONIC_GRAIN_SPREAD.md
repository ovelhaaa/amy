# G4 · Dispersão harmônica

A página SHAPE disponibiliza Free, Chromatic, Octaves, Fifths + Octaves, Unison, Fifths, Scale e Chord. Os IDs dos seis modos G3.1 continuam iguais.

Scale recebe uma máscara de classes da escala selecionada, derivada da mesma tabela usada pelo Quantizer. Uma mudança de escala vale para novos grãos. Chord recebe a máscara das notas que o Runtime já admitiu para o grupo do emitter. Isso permite respeitar a saída de Chord Assist e Harmonic Pads sem harmonizar a nota uma segunda vez. O grupo mantém seu contexto durante o gate ou release. Um acorde tocado manualmente como grupos independentes não gera uma máscara inferida. Grupos sem máscara usam uníssono.

Em cada disparo harmônico são examinadas até 25 notas MIDI em torno da nota do emitter, incluindo a transposição Pitch corrente. O candidato mais próximo da dispersão aleatória é escolhido dentro da largura permitida. Se a faixa estiver vazia, o grão mantém a nota base transposta. Pitch Bend continua expressivo e atua após a escolha. A afinação depende da Root Note do material. O modo de pitch contínuo continua acompanhando alterações de pitch ou bend em grãos já ativos. As escolhas de classe são feitas no disparo.

O laboratório mantém os controles G3.1. Os modos Scale e Chord do firmware exigem contexto do Runtime para reprodução equivalente, ainda sem importação JSON pelo firmware.
