# G3.1 · Caminho FX compartilhado

No caminho G2, AUDIO_EXT0 e AUDIO_EXT1 entram como osciladores PCM promovidos ao formato interno. Mistura por bus, EQ e efeitos antecedem o ganho `0.1 × volume[bus]` e a conversão S2L em `amy_fill_buffer`. A saída seca do granular chega ao master P4my sem essa conversão adicional. A atenuação do caminho G2 elimina sinais pequenos antes do master, segundo as fixtures de regressão G2 reexecutadas na G3.1. O impulso de 16.000 códigos saiu com 1.570 em ambos os canais, o seno de pico 8 virou silêncio e o seno de pico 32.767 saiu com 3.215.

| Opção | Resultado da investigação |
| --- | --- |
| Pré-ganho de AUDIO_EXT | Mais códigos na quantização final podem vir à custa de headroom interno e do dry/wet. Exige medir extremos, canais, impulsos e caudas com ganho antigo e novo. |
| Ganho ou injeção por bus antes de FX | O hook público atua após FX. Uma extensão pré-FX precisa de um ponto de soma delimitado e testes de equivalência bit a bit com gate desligado. Ganho antes da conversão também precisa de medição de margem. |
| Granular seco | Escolhido para a qualificação. Preserva o ganho global original e o compartilhamento do AMY com o sampler PCM e demais recursos. |

O render AMY continua drenando caudas e avançando relógio e eventos enquanto o granular seco toca. Silêncio de um bloco é insuficiente para inferir repouso de efeitos ou fila. Suspensão segura precisaria de um protocolo para caudas, relógio, comandos e retorno ao AMY. Nenhum hook ou ganho novo entrou no núcleo. Não houve qualificação de processamento FX novo.
