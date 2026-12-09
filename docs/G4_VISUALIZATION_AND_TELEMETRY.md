# G4 · Visualização e telemetria

O worker calcula o resumo de mínimos e máximos em 160 bins ao publicar uma fonte. A UI valida a geração antes de usar o resumo. Marcadores vêm dos grãos reais do Router. Cada marcador contém início e cursor comprimidos em 16 bits, direção, slot de emitter e fração da duração. A direção é indicada por ponta, o emitter por linha e os finais de grão por intensidade da cor.

O Audio Owner publica até 16 marcadores a aproximadamente 10 Hz em um pipe SPSC com dois slots utilizáveis. Um pipe cheio descarta o snapshot e incrementa o contador. A UI descarta marcadores de outra geração e repinta a waveform ao mudar o resumo, a região, a posição, Spray ou marcadores. O min/max fica em cache. Um repintado da região dinâmica recompõe a camada estática nela. O DSP mantém PCM e estado de vozes sob ownership exclusivo.

A tela de diagnóstico granular mostra pool, emitters, densidade solicitada, taxa efetiva em uma janela medida pelos frames do engine, descartes por capacidade e justiça, clips, ganho instantâneo do peak guard, tempo médio e máximo de render do engine e perda de snapshots. Refill, deadlines do pipeline, stack, heap e PSRAM continuam na telemetria do perfil de bancada. Tempo de UI, custo de marcadores e latência física requerem medição na placa.
