# G3.1 · Freeze, Position e Scan

Freeze suspende o deslocamento automático do centro enquanto novos grãos continuam saindo. Ao mover Position, o DSP ancora a mudança no centro atual, absorve o offset acumulado e suaviza a busca da posição pedida. Size, Density, Spray e Pitch continuam ativos. Um grão em curso mantém seu ponto de partida, região e fase de leitura. Ao soltar Freeze, o scan retoma o centro atual com a velocidade suavizada.

O laboratório desenha uma linha tracejada para a posição solicitada, uma linha laranja para o centro efetivo e sombreamento para o alcance de Spray. O modo Offset G3 mantém a soma de Position com o offset acumulado e bloqueia a suavização de Position durante Freeze. Esse é o modo de comparação rígida. Nos dois modos Freeze congela o movimento de leitura. O SampleStore mantém PCM imutável.

Use a fixture Freeze e Position para ouvir duas mudanças de região seguidas da retomada do scan. Para validar na placa, selecione GRAIN, execute `grain freeze 1`, mova `grain knob 1` e observe o centro variar no status enquanto Scan permanece pausado. Ao executar `grain freeze 0`, espere retomada a partir da região visitada.
