# G1 — Reprodução PCM

O núcleo é C++17 e pode ser compilado sem ESP-IDF, LVGL ou FatFs. O
incremento leva em conta taxa de origem, taxa de 48 kHz, diferença
cromática em relação à nota fundamental, afinação e bend de ±2 semitons.
A posição é fracionária e os extremos da região limitam os dois acessos
da interpolação. A razão é recalculada por evento. A saída de 256 frames
reutiliza os buffers da aplicação.

A última nota emitida vence. Acordes dão prioridade à última nota
admitida no grupo, sem simular polifonia. Toda nova nota reinicia a
leitura. Não há retorno à nota anterior nem legato. Em gate, o Note Off
da identidade corrente inicia release, salvo enquanto o sustain do
Runtime retiver a nota. One-shot ignora Note Off e chega ao fim da região.
Stop/Panic usa uma rampa curta. O ataque mínimo dura 64 frames, o fim da
região aplica fade e os canais conservam sinal e ordem. Pan é balanço
linear no estéreo e distribui ganho no mono, com 20% de headroom antes
do master existente. Os knobs de pitch e root alteram a razão no próximo
bloco. Start, End, Attack, Release e Reverse entram na próxima nota.
Ganho e pan são aceitos na fronteira de bloco e suavizados em 64 frames.

`sample play` seleciona PCM e toca na taxa física original, respeitando
região, reverse, ganho e pan. `sample stop` interrompe a voz no próximo bloco, inclusive se a fila de parâmetros estiver cheia. AMY pode ser
reativado pelo seletor. O sampler usa apenas dados da gravação concluída,
do WAV importado ou da fixture sintética, sem monitoramento live.

O leitor WAV aceita PCM linear de 16 bits, mono ou estéreo, de 8 a
96 kHz. Examina RIFF e até 1.024 chunks, aceita data antes de fmt e ignora
chunks desconhecidos com padding correto. Verifica byte rate, align,
limite RIFF, tamanho físico e alocação antes de publicar. As fixtures
de impulso, seno, rampa, ruído, percussão e estéreo podem ser regeneradas
com `python smk-p4/tests/generate_g1_fixtures.py build/g1/fixtures`.
