# G3 · Scan, pitch e regiões

A posição base combina Position, a região selecionada e o deslocamento do scan. Cada frame avança o deslocamento por `Scan × taxa da fonte / taxa de saída`. O deslocamento faz wrap e é compartilhado pelos emitters, que disparam em fases próprias. Freeze mantém a base imóvel, inclusive a suavização de Position. Os disparos continuam com Spray, Size, Density e Pitch atualizados. Soltar Freeze retoma o scan e a aproximação ao Position atual.

O incremento de cada grão combina taxa da fonte, nota relativa à raiz, Pitch, bend e desvio aleatório. Pitch e bend agem no próximo grão, mantendo o incremento dos grãos já em curso. Pitch usa a rampa de 20 ms na preparação dos próximos grãos. O áudio estéreo lê a mesma posição fracionária nos dois canais.

Wrap interpola através da junção da região e limita os taps à região. Clamp segura o último frame válido em cada direção. Reflect dobra a fase dentro da região e usa taps limitados nas extremidades. Fade termina o grão na primeira borda alcançada, encurtando sua janela. Cada grão mantém os limites capturados no disparo. Alterar a região muda novos grãos e reinicia o deslocamento do scan. Uma substituição de PCM encerra todos os grãos antigos.

A fase double conserva precisão por toda a extensão admitida. No loop normal, Wrap/Reflect fazem um ajuste por comparação, com o step reduzido no disparo. O scan só usa resto por frame se o step for maior ou igual ao comprimento de uma região curta. As alternativas float absoluto e ponto fixo ficam condicionadas a comparação de precisão e custo na Guition.
