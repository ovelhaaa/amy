# G1 — Viabilidade de efeitos compartilhados

O sampler da G1 é seco. `amy_fill_buffer()` em `src/amy.c` opera buffers
`fbl` por bus, por canal contíguo em `SAMPLE` (s8.23 na configuração fixa). Consolida
os cores, aplica EQ, Chorus modulado, Delay e Reverb e só então executa
ganhos por bus, soma, processamento de saída e conversão PCM16.
O PCM visto pelo handoff já atravessou essa cadeia. O hook de pós-bus
recebe o buffer depois dos FX e não fornece um ponto seco.

O código upstream já oferece `amy_set_external_input_buffer()` e os
osciladores AUDIO_EXT0/1. A API copia um bloco PCM intercalado. Cada
oscilador separa seu canal, converte PCM16 Q15 com `L2S` e usa a amplitude do
oscilador antes do mix/pan e do bus. A alternativa consome orçamento de
oscilador/instrumento, depende de ownership de canal/bus e passa pelo
ganho e limitador do AMY. O BPM global do Runtime é o relógio adequado
para resolver divisões de Delay nos dois engines. Reservar osciladores
ou alterar o ganho de referência nesta versão interferiria em gates de
presets, capacidade, Recall e igualdade PCM.

Para um experimento posterior, reservar explicitamente os recursos de
entrada externa em uma variante de bancada e conferir o mapeamento
estéreo e a escala em impulso, seno e silêncio. Comparar caminho AMY sem
injeção bit a bit, medir picos, clipping, caudas e o prazo de 5,333 ms com
os dois motores. Avaliar um hook pré-FX somente se a entrada por
osciladores consumir margem inadequada. Definir drenagem das caudas e
o momento de restauração antes de ligar FX aos knobs PCM.
