# G3.1 · Pitch, janelas e bordas

Latch mantém o incremento até o fim do grão. Contínuo preserva fase e interpola a razão de transposição por emitter a cada 32 frames. O DSP calcula uma exponencial por emitter nessa fronteira, e usa a razão no incremento dos grãos ativos selecionados nesse modo. Fade conserva Latch porque sua duração depende da distância até a borda no disparo. Os outros modos preservam a aritmética de Clamp, Reflect e Wrap, incluindo regiões mínimas e redução de passos que cruzam múltiplas vezes o período.

Pluck acrescenta ataque linear no primeiro 1/16 e decay quadrático nos 15/16 restantes. As três janelas G3 permanecem disponíveis, com início e fim em zero. O teste percussivo observou primeiro limiar em 93 frames no Pluck e 234 no Hann. A escolha da janela permanece discreta. Uníssono e Quintas são opções adicionais de dispersão. Listas de chord tones e scale degrees ficam reservadas para integração futura com o Harmony existente.

Smooth Wrap aproxima os dois lados da junção da média de suas extremidades por uma curva cúbica, em até 32 frames de cada lado e somente em regiões com pelo menos quatro frames. Ele preserva o período da região. Na fixture de rampa descontínua, o maior passo adjacente caiu de 0,4191 para 0,0106 FS com RMS praticamente igual. O método arredonda conteúdo perto da junção. A/B inclui leitura reversa e Hermite nesse cenário.
