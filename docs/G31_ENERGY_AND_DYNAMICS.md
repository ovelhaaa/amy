# G3.1 · Energia e dinâmica

Fixa, Estimada e Medida preservam os cálculos legados. A Estimada usa Density solicitada, Size, emitters e energia da janela. Em saturação a estimativa pode crescer mesmo com disparos rejeitados. A Medida usa a soma quadrática dos pesos das janelas ativas. Dinâmica considera a ocupação real e o peso de cada canal depois de janela, velocity, envelope e panorama. Filtra a potência em 100 ms e usa o inverso da quarta raiz acima de um, preservando aumento gradual de nível com a sobreposição.

Em Dinâmica o guard usa o pico real do sinal misturado com a cauda de voz antes da transição de Panic. Ele limita a 0,95 FS, com entrada imediata e recuperação nominal de 20 ms. O monitor informa compensação, gain de guard, maior redução, frames de atuação, energia estimada e observada. Pico e RMS do monitor têm janelas distintas. O RMS usa a potência filtrada pelo DSP. A CLI também mede RMS integral e mínimos/máximos de janelas de 100 ms no terço central.

A matriz de 2.250 casos cruzou 5 durações, 5 densidades, 1/4 notas, 3 pools e 3 janelas com cinco fontes. Registrou zero clipes e RMS integral de 0,0057 a 0,8468 FS. A faixa inclui intencionalmente fontes e transientes de níveis diferentes. No teste de alta correlação, Dinâmica atingiu RMS 0,8222 frente a 0,4270 em Medida, com guard ativo em 111.406 de 120.000 frames. Essa carga extrema mostra por que Gain ainda é um controle necessário. Verifique pumping em material real antes da qualificação física.

A G3.1 não incorpora estimativa de correlação por pares. O custo e a vantagem musical de um estimador ainda precisam de ensaio. A fixture correlacionada permite ouvir os quatro modos no mesmo cenário.
