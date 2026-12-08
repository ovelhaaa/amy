# G3 · Controles e manual de exploração

| ID | Controle | Faixa | Efeito |
| ---: | --- | --- | --- |
| 0 | Position | 0–100% | Centro de leitura relativo à região |
| 1 | Size | 5–500 ms | Grãos curtos revelam pulsos, longos mantêm trechos do som |
| 2 | Density | 0,5–80 por s/emitter | De eventos esparsos a textura sobreposta |
| 3 | Spray | 0–100% | Espalha pontos de início, com wrap na região |
| 4 | Pitch | ±24 semitons | Transpõe os novos grãos sem mudar o scan |
| 5 | Pitch Spread | 0–12 semitons | Detune contínuo ou intervalos quantizados |
| 6 | Scan | −2× a +2× | Percorre o material em ambas as direções |
| 7 | Stereo Spread | 0–100% | Abre o panorama aleatório de cada grão |
| 8 | Jitter | 0–100% | Varia os intervalos no modo Jitter |
| 9 | Reverse Probability | 0–100% | Frequência de grãos reversos |
| 10 | Size Spread | 0–100% | Varia tamanho até ±90% da base, dentro dos limites |
| 11 | Texture | 0 Hann, 1 triangular, 2 trapezoidal | Perfil de amplitude |
| 12/13 | Attack/Release | 1–2000 / 1–3000 ms | Entrada da voz e fade depois de soltar |
| 14 | Gain | 0–100% | Ganho do motor independente do master |
| 15 | Interpolação | 0 linear, 1 Hermite | Compara processamento e qualidade de leitura |
| 16 | Scheduler | 0 Regular, 1 Random, 2 Jitter | Cadência dos disparos |
| 17 | Bordas | 0 Wrap, 1 Clamp, 2 Reflect, 3 Fade | Comportamento ao alcançar o fim |
| 18 | Dispersão de pitch | 0 contínua, 1 semitons, 2 oitavas, 3 quinta/oitava | Quantiza apenas o desvio |
| 19 | Compensação | 0 fixa, 1 estimada, 2 medida | Ajusta o nível conforme a sobreposição |
| 20 | Freeze | 0/1 | Mantém o centro e gera novos grãos |
| 21 | Distribuição | 0 uniforme, 1 triangular, 2 central | Concentra posição, duração, pitch e panorama |

Para explorar uma vogal, selecione uma região tonal, aplique Hann e mova Position até achar o trecho desejado. Ative Freeze e toque um acorde com Size perto de 100–200 ms. Aumente Spray aos poucos se quiser misturar trechos vizinhos. Para percorrer a gravação mantendo a afinação, libere Freeze e ajuste apenas Scan. Para fragmentar uma percussão, reduza Size e Attack, use alta dispersão de posição e compare Regular com Jitter.

Density, Scan, Gain, Position e Pitch passam por filtros de 20 ms. Região, janela, leitura, reverse, panorama e desvio de cada grão são capturados no disparo. Attack é preparado no Note On e Release no Note Off. Quinta e oitava só entram quando Pitch Spread alcança seus respectivos intervalos. BPM é referência visual na fase GRAIN. PULSE e sincronização rítmica dos grãos ficam para outra etapa.

Web MIDI usa uma associação de bancada para CC21–28 e CC29–36, nos dois bancos observados pela G2. A ordem é Position, Size, Density, Spray, Pitch Spread, Scan, Stereo Spread e Texture. No P4 o mesmo conjunto está disponível por `grain knob 1–8`, enquanto o roteamento MIDI dos bancos da G2 permanece em uso no modo PCM. Páginas GRAIN/SAMPLE/MOD-FX e MIDI Learn ficam para G4. Nenhum filtro ou LFO granular foi cadastrado.
