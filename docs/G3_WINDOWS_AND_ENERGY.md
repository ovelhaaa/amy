# G3 · Janelas e energia

| Janela | Perfil | RMS contínuo | Uso |
| --- | --- | ---: | --- |
| Hann | 0,5 − 0,5 cos(2πt), LUT interpolada de 257 pontos | 0,6124 | Nuvens, pads e sobreposição suave |
| Triangular | 2 min(t, 1−t) | 0,5774 | Transições curtas com pouca sustentação |
| Trapezoidal | min(1, 8 min(t, 1−t)) | 0,9129 | Sustentação longa e pulsos mais pronunciados |

Todas têm pico nominal unitário e primeiro/último frames em zero. Duração de um ou dois frames em Fade produz zero. O centro e o topo são aproximados pela discretização usual. A tabela Hann é preparada na inicialização. Janelas adicionais assimétricas ficaram para uma comparação auditiva futura.

Em mono, o panorama por grão usa raiz quadrada dos ganhos complementares. No estéreo, cada canal permanece no seu lado. O balanço atenua o lado oposto sem crossfeed. Consulte os manifestos para RMS de soma mono e cosseno L/R, calculados em toda a saída da fixture.

Ganho-base é 0,7 antes de Gain, velocity e envelope. A opção Fixa deixa a compensação em 1 em regime. A Estimada usa densidade × duração × emitters × RMS² da janela. A Medida usa a soma dos pesos quadráticos das janelas em curso, incluindo balanço. Ambas suavizam potência em 100 ms e atenuam pelo inverso da raiz quadrada acima de um. Não há reforço por pouca ocupação. O denominador também tem um piso em função da soma coerente máxima teórica dos pesos, para picos que excederiam o espaço de saída.

Ouça `fixed.wav`, `estimated.wav` e `measured.wav` com a fonte de alta correlação. As três variantes usam o mesmo seed, acorde e parâmetros. As métricas mostram as diferenças de nível, e a avaliação de pumping e transientes fica para audição.
