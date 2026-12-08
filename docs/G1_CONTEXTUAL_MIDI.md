# G1 — MIDI contextual

O perfil de dispositivo continua identificado por USB 4353:4B4D, cabo
0, CH1 para knobs. CH10 e os transportes continuam no caminho existente.
Em AMY o adaptador mantém sua rota e seus destinos anteriores. Em PCM,
o Banco A usa CC21–28 em ordem para Start, End, Pitch, Root, Attack,
Release, Pan e Gain. O Banco B não encaminha FX para o motor seco.
O banco físico continua observado independentemente da tela. O perfil
PCM inicial tem uma página lógica fixa SAMPLE.

O pickup usa a classe existente `performance::Pickup`: a primeira
travessia devolve o alvo confirmado sem saltar ao valor físico. Mudança
de geração do engine, sample, USB ou dispositivo reinicia o pickup.
Edição externa de um alvo confirma uma nova posição de pickup. A
mailbox de sample valida a geração novamente no Audio Owner. As teclas
e notas passam pela política musical normal antes do destino.

O painel SAMPLE mostra engine confirmado, nome, origem, duração, taxa,
root, resultado do SD e catálogo. Play/Stop/Reverse e sliders enviam
pedidos ao dono correspondente. A atualização é limitada e o painel
é criado sob demanda. A waveform ficou fora desta etapa. As páginas planejadas abaixo permanecem como contrato para o futuro.

| Knob | GRAIN | SAMPLE | MOD/FX |
| --- | --- | --- | --- |
| K1 | Position | Start | Attack |
| K2 | Size | End | Release |
| K3 | Density | Loop Start | Cutoff |
| K4 | Spray | Loop End | Resonance |
| K5 | Pitch Spread | Root Note | LFO Rate |
| K6 | Scan Speed | Reverse | LFO Depth |
| K7 | Stereo Spread | Bit Depth | Delay Mix |
| K8 | Texture | Sample Rate | Reverb Mix |

Nenhum desses destinos granulares é exposto ao firmware da G1.
