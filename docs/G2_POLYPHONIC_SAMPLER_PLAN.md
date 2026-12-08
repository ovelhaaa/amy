# G2 — Plano para sampler polifônico

1. Qualificar o caminho físico da G1 com WAV e com gravação. Medir por
   bloco as margens de CPU, stack, PSRAM e refill sob LVGL e USB.
2. Preservar o roteamento musical e transformar a voz PCM única em um
   pool com capacidade explícita. Cada voz retém posição, razão, estado
   ADSR e identidade. Testar acordes, sustain, retrigger e Note Off
   cruzado. Definir voice stealing com preferência por release e rampa.
3. Acumular em buffer pré-alocado com headroom. Verificar clipping e
   determinismo em acordes repetidos. Introduzir loops explícitos após
   validar os pontos de início/fim e crossfade.
4. Estender o protocolo de retenção apenas se houver mais de um sample
   ativo. Descarte e substituição devolvem cada referência ao worker.
5. Qualificar FX em variante isolada após confirmar equivalência AMY,
   ganho, orçamento de vozes e caudas. Manter suporte para sample mono
   e estéreo e metadata por geração.

A primeira entrega G2 deve usar um pool pequeno medido na placa.
Streaming, layers, granular e engines externos ficam em incrementos
posteriores.
