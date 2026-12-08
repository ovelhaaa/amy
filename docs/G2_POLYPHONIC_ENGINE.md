# G2 · Sampler polifônico

A G2 usa o standalone ESP32-P4 P4my da G1, commit `ddc61495`, sobre os PRs pendentes #51, #50 e #49. O alvo ESP32-S3 de `specs.md` é um produto distinto. A linha de boot splash divergiu antes da G1 e permanece no seu checkout.

## Ownership e admissão

O Audio Owner continua aplicando Harmony Assist, Quantizer, Chord Assist, Harmonic Pads, Arp e Sequencer. O sampler recebe as notas resultantes. Sustain e pertencimento à origem continuam no Runtime. Cada nota PCM recebe a identidade monotônica do grupo e o slot do dono. O protocolo USB-MIDI conserva a limitação de não distinguir duas instâncias da mesma tecla e canal quando o próprio dispositivo atrasa um Off físico.

O pool contém até oito estruturas fixas. O perfil G2 escolhe quatro vozes. As opções Kconfig de uma e oito vozes servem a diagnóstico e ensaio. Um acorde maior que o pool é rejeitado inteiro. A admissão do Runtime conserva seu teto de grupos e notas. Dentro dessa admissão, o sampler reutiliza voz livre, prefere release e depois escolhe menor amplitude estimada com desempate por idade. As notas do próprio grupo recém-admitido são protegidas. A substituição interpola por 64 frames desde o último valor estéreo da voz. Off ou bend de uma identidade roubada não afeta outra nota.

O worker continua responsável pela memória. Há um único empréstimo PCM imutável, compartilhado pelo pool. O Audio Owner descarta as leituras antigas no limite de bloco e termina a rampa com valores escalares armazenados. O worker reaproveita os slots devolvidos. Troca de sample no PCM, Stop e troca de engine invalidam notas pendentes. Play fica condicionado às gerações e ao engine confirmado. A fila de parâmetros continua limitada a 16 comandos e Stop usa o sinal fora da fila.

## Nível e envelopes

O renderer soma em float estéreo por frame e converte na saída para PCM16. Cada voz usa no máximo 0,8 dividido pela capacidade, com velocity, ganho e pan. A compensação é fixa durante o acorde. O master P4my continua no ponto comum de saída.

Attack parte de 64 frames e soma 1 ms por unidade. Decay parte de 1 frame e soma 4 ms por unidade. Sustain é 0–100%. Release parte de 64 frames e soma 4 ms por unidade. A curva linear é padrão; a quadrática é opcional. Release começa no nível alcançado. Presets, regiões e envelope são capturados no disparo. Ganho, panorama, root, pitch e bend atualizam vozes ativas com suavização; a região e os parâmetros SK passam a valer no próximo disparo.

O render usa pool, RAM estática e buffers da G1, sem I/O, LVGL, espera ou alocação. Veja os ensaios de recursos e as restrições físicas em [resultados](G2_TEST_RESULTS.md).
