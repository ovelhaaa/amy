# P4my — Expansão híbrida: sampling, síntese granular e controle performático

Diretrizes de projeto / dezembro 2026

Proposta v0.1 • 03/12/2026 • Documento de trabalho

Evoluir o sintetizador AMY para um instrumento de criação e performance que permita capturar sons, tocar samples cromaticamente, esculpir nuvens de grãos e combinar síntese tradicional com manipulação de áudio — preservando a identidade e os recursos já desenvolvidos no P4my.

## 01 / Direção musical

- Capturar uma voz ou um objeto sonoro pelo microfone integrado e tocar o resultado no SMK25, à maneira do Casio SK-1.

- Transformar samples em pads, drones, texturas rítmicas e instrumentos polifônicos; controlar a transformação com knobs e pads, sem depender da tela.

- Reaproveitar os timbres do AMY por resampling digital e, futuramente, combinar motores em layers e splits.

- Manter o arpejador, a assistência harmônica, o BPM global, os efeitos e o Performance Lock como infraestrutura comum.

## Plataforma de partida

| **Componente**                | **Função proposta**                                                     |
|-------------------------------|-------------------------------------------------------------------------|
| Guition JC4880P433 / ESP32-P4 | Renderização DSP, interface LVGL 800 × 480 e gerenciamento de recursos. |
| ES8311 + microfone integrado  | Captura de áudio mono; validar pinout, clock e driver na revisão real.  |
| PCM5102                       | Manter a saída estéreo externa existente.                               |
| MicroSD de 8 GB + PSRAM       | Biblioteca persistente de samples e buffers de trabalho em RAM.         |
| SMK25                         | Teclado MIDI, encoders e pads com perfis contextuais.                   |

Escopo: proposta de evolução, não uma especificação já validada em hardware. Metas e mapeamentos são ajustáveis após medições e testes musicais.

## Arquitetura e integração

A expansão deve ser incremental, sem substituir o AMY nem romper o caminho de áudio atualmente funcional.

| **Fluxo lógico**                                              |
|---------------------------------------------------------------|
| SMK25 / Touchscreen → Eventos MIDI e controles contextuais    |
| Performance: notas, Harmony, Quantizer, Arp e clock global    |
| Roteador de engines → AMY \| SAMPLER \| GRAIN / CLOUD / PULSE |
| Mixer estéreo → efeitos compartilhados → I2S TX → PCM5102     |

## Captura e gerenciamento de áudio

Microfone → ADC ES8311 → I2S RX → buffer DMA interno → buffer de gravação em PSRAM. O cartão SD recebe e fornece arquivos por uma tarefa de armazenamento; samples ativos são publicados para o DSP por troca segura de referências. Resampling interno captura um ponto selecionado da cadeia digital, inicialmente pré-FX e posteriormente pós-FX.

## Contratos entre módulos

- Engine: inicialização, noteOn/noteOff, parâmetros, renderização de bloco estéreo, reset e telemetria. IDs de parâmetros estáveis, independentes da interface.

- SampleStore: metadados, PCM, pontos de loop, nota fundamental, carregamento, descarregamento e salvamento WAV; buffers ativos imutáveis durante a leitura.

- MIDI Router: resolução de CC, pads, modo absoluto/relativo, perfis e bancos; entrega de eventos sem bloqueio ao áudio.

- FX Bus: reutilizar efeitos existentes se a arquitetura permitir; caso estejam acoplados ao AMY, extrair ou criar um adaptador somente após testes de equivalência.

## Regras de tempo real

Sem leitura de SD, alocação dinâmica, locks bloqueantes ou logging na renderização. Usar filas limitadas, suavização de parâmetros e transições com fades. Manter buffers DMA em memória compatível com DMA; avaliar a PSRAM para PCM e tabelas de janela. Começar com um engine ativo; layers só após medir margem de CPU e memória.

O P4 dispõe de múltiplas interfaces I2S, mas a disponibilidade efetiva, o roteamento e a configuração do ES8311 devem ser verificados na placa e no firmware. Não assumir pinagem de uma Guition semelhante.

## Sampling e armazenamento

Primeiro construir uma infraestrutura de captura e reprodução robusta; depois utilizá-la como base para todos os modos baseados em samples.

## Fluxo de criação de um instrumento

- Selecionar fonte: microfone, WAV do SD ou resampling interno. Armar gravação manual ou por limiar, com pequeno pré-roll opcional.

- Gravar, visualizar waveform, aparar início/fim, remover DC e ajustar ganho; preservar o PCM original. Definir nota fundamental manualmente ou por estimativa de pitch com indicador de confiança.

- Tocar cromaticamente por MIDI; oferecer loop, reverse, ADSR e interpolação linear inicial. Utilizar fades nos pontos de loop para reduzir cliques.

- Salvar WAV e metadados (root note, regiões, tags, parâmetros) separadamente. Tratar falta de SD, espaço insuficiente e arquivos ausentes sem travar o instrumento.

## Modos iniciais

| **Modo** | **Comportamento**                                                                                                                          |
|----------|--------------------------------------------------------------------------------------------------------------------------------------------|
| CLASSIC  | Sampler cromático polifônico; velocidade de leitura determina afinação e duração.                                                          |
| SK       | Inspiração no Casio SK-1: captura rápida, resolução e taxa reduzidas, aliasing e loops como escolhas estéticas; degradação não destrutiva. |
| RESAMPLE | Gravação digital do próprio AMY, inicialmente sem monitoramento do microfone e sem realimentação digital involuntária.                     |

## Orçamento de armazenamento

| **PCM mono / 16 bits** | **10 s** | **30 s** |
|------------------------|----------|----------|
| 22,05 kHz              | 441 kB   | 1,323 MB |
| 44,1 kHz               | 882 kB   | 2,646 MB |
| 48 kHz                 | 960 kB   | 2,880 MB |

Valores decimais, sem cabeçalho WAV. A meta inicial de 10–30 s depende da PSRAM realmente livre. Um cartão nominal de 8 GB comporta cerca de 25 h de PCM mono a 44,1 kHz/16 bits, antes de descontar formatação e outros arquivos.

## Biblioteca no SD

Estrutura sugerida: /p4my/samples/, /p4my/presets/, /p4my/midi/, /p4my/soundfonts/. Usar IDs persistentes e caminhos relativos. Pré-carregar samples curtos; streaming e cache de bancos extensos ficam para uma etapa posterior. Exportar/importar arquivos sem depender de formatos proprietários.

## Motor granular

Um núcleo DSP agnóstico de hardware, testável em desktop/WASM, com modos musicais que compartilham a mesma infraestrutura de grãos.

| **Modo**       | **Objetivo musical**                                                         |
|----------------|------------------------------------------------------------------------------|
| GRAIN          | Instrumento cromático polifônico: afinação por nota MIDI e envelope por voz. |
| CLOUD          | Texturas, drones, freeze, dispersão temporal e estéreo.                      |
| PULSE          | Disparos sincronizados ao BPM, fragmentação e repetição rítmica.             |
| STRETCH / LIVE | Expansões: alongamento, granulação de buffer circular e captura contínua.    |

## Parâmetros do núcleo

| **Parâmetro**        | **Faixa ou comportamento inicial**                                              |
|----------------------|---------------------------------------------------------------------------------|
| Position / Scan      | Posição normalizada e velocidade de deslocamento (inclusive parada e reversão). |
| Grain Size / Density | 10–500 ms; densidade em grãos/s ou divisões musicais.                           |
| Spray / Pitch Spread | Dispersão temporal e tonal; opcionalmente quantizada à escala.                  |
| Stereo / Texture     | Panorama aleatório ou controlado; janelas Hann, triangular, trapezoidal.        |
| Pitch / Reverse      | Transposição contínua ou por semitons; probabilidade de leitura inversa.        |
| Freeze / Envelope    | Congelar região de leitura; ADSR e comportamento de note-off.                   |

## Implementação e musicalidade

- Pool fixo de grãos; interpolação linear inicial; janela suave e normalização de ganho por sobreposição. RNG determinístico para testes.

- Meta exploratória: 8–16 grãos simultâneos totais, com limite explícito por voz e política de descarte; ampliar apenas após benchmark.

- Separar pitch da velocidade de scan; controlar mudanças de posição sem cliques. Definir comportamento nas bordas do sample e no freeze.

- Matriz de modulação futura: LFOs, velocity, envelope, random por grão, nota MIDI e BPM → posição, tamanho, densidade, pitch e filtro.

Referências de interação e sonoridade: Mutable Instruments Clouds, Tasty Chips GR-1, Torso S-4, 1010music Lemondrop e Arturia MicroFreak. São inspirações, não compromissos de reprodução de algoritmos.

## Controle físico e interface

O SMK25 deve ser uma extensão do instrumento. A prioridade é tocar e esculpir o som sem interromper a performance para navegar pela tela.

## Perfil MIDI granular: três páginas

| **Knob** | **GRAIN**     | **SAMPLE**   | **MOD / FX** |
|----------|---------------|--------------|--------------|
| K1       | Position      | Sample Start | Attack       |
| K2       | Size          | Sample End   | Release      |
| K3       | Density       | Loop Start   | Cutoff       |
| K4       | Spray         | Loop End     | Resonance    |
| K5       | Pitch Spread  | Root Note    | LFO Rate     |
| K6       | Scan Speed    | Reverse      | LFO Depth    |
| K7       | Stereo Spread | Bit Depth    | Delay Mix    |
| K8       | Texture       | Sample Rate  | Reverb Mix   |

## Pads e navegação performática

| **Pad** | **Ação**        | **Pad** | **Ação**       |
|---------|-----------------|---------|----------------|
| P1      | Página GRAIN    | P5      | Freeze         |
| P2      | Página SAMPLE   | P6      | Reverse        |
| P3      | Página MOD / FX | P7      | Resample       |
| P4      | Record / Stop   | P8      | Hold / Release |

Mapeamento proposto: três páginas lógicas no P4my, independentemente dos bancos físicos do SMK25. Segundo banco físico, se disponível e distinto no MIDI, pode selecionar oito samples. As ações de gravação e resampling devem ter estados visíveis e evitar sobrescrita acidental.

## Comportamento do mapeamento

- Perfis por engine: os mesmos CCs podem controlar cutoff no AMY, pontos de loop no sampler e tamanho/densidade no granular. Selecionar o perfil automaticamente na troca de engine.

- Banco MIDI independente da tela; indicador permanente do banco, parâmetros e valores. Confirmar CCs, canais, pads e protocolo absoluto/relativo do SMK25.

- Para CC absoluto, soft takeover; para relativo, aplicar incrementos conforme protocolo real. Suavizar valores e implementar MIDI Learn por parâmetro e por perfil.

- Salvar perfis no SD separados dos presets sonoros. Preservar mapa ao trocar patch; manter um perfil de fábrica restaurável.

## Interface LVGL

Waveform com marcadores de início/fim/loop, posição de scan e grãos ativos; controles REC, PLAY, FREEZE e SAVE; medidor de entrada e espaço livre. Identidade off-white, cinza escuro e laranja. A visualização deve ser desacoplada do áudio, usando resumos da waveform e atualização limitada.

## Roteiro de desenvolvimento

Entregar incrementos utilizáveis e verificáveis; estabilizar o sampler e o granular antes de importar outros engines.

| **Fase**                | **Entrega / critério de passagem**                                                                                                                          |
|-------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------|
| G0 · Auditoria          | Fixar baseline do P4my; revisar build, roteamento I2S, PSRAM livre, pinagem e licença dos módulos. Captura ES8311 e saída PCM5102 coexistem sem regressões. |
| G1 · Infraestrutura     | Abstração mínima dos engines, registro de parâmetros e perfis MIDI; testes de regressão do AMY e Performance Lock.                                          |
| G2 · Recorder           | Captura PCM, waveform, salvar/carregar WAV; testes de SD ausente e interrupção da gravação.                                                                 |
| G3 · Sampler / SK       | Notas MIDI, loop, envelope e lo-fi; teste de polifonia, afinação e bordas.                                                                                  |
| G4 · Granular DSP       | Núcleo C/C++ com testes native/WASM, modos GRAIN e CLOUD; seleção por audição, benchmark e limites de grãos.                                                |
| G5 · Performance        | Integração SMK25, MIDI Learn, UI granular, Harmony, Arp, BPM e FX; evitar saltos e notas presas.                                                            |
| G6 · Resampling / PULSE | Captura interna, freeze, grains rítmicos; depois live granular e modulação.                                                                                 |
| G7 · Expansões          | Plaits, SoundFont, wavetable, FM e layers/splits conforme capacidade e licenças.                                                                            |

## Qualificação técnica

Medir tempo de renderização máximo e percentis versus prazo do bloco; underruns/overruns; heap interno e PSRAM livre; stack; latência MIDI e de captura; estabilidade com LVGL e SD ativos. Executar stress test de troca de preset, notas simultâneas, gravação, freeze, mudança de banco e remoção de SD. Meta: zero underruns observados no cenário de teste definido, com margem de renderização documentada.

## Cardenza e referências de implementação

Auditar antes de importar: CardenzaSynth e fork AMY (motores, código portátil, diferenças de API e licenças); Plaits (síntese macro) e projetos SF2 para ESP32. Priorizar reaproveitamento seletivo, sem trocar todo o firmware. Repositórios para revisão:

github.com/ovelhaaa/amy

github.com/203-Systems/CardenzaSynth · github.com/203-Systems/amy

github.com/203-Systems/CardenzaHAL

github.com/pichenettes/eurorack · github.com/copych/ESP32_SF2_Sampler_Synthesizer

Pendências: confirmar revisão Guition, pinagem e clock, PSRAM disponível, taxa de áudio atual, protocolo real dos encoders e pads, integração dos FX e licenças. Nenhuma meta de desempenho representa benchmark já executado.
