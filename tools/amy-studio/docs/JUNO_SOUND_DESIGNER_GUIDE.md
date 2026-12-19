# P4my Studio — Guia do Juno Sound Designer (E3)

Este guia descreve o fluxo musical, os módulos, os controles, os atalhos e as limitações do editor **P4my · Juno Sound Designer** integrado ao **P4my Studio Reference**.

## 1. Fluxo de trabalho e arquitetura

O editor opera integralmente sobre o runtime compartilhado com o firmware ESP32-P4 (`guition-editor-8`, 48 kHz, blocos de 256 frames, 8 vozes, 64 osciladores, 229 patches factory e Parameter Contract v1). Não há segundo motor de síntese no frontend.

A disposição visual acompanha o fluxo subtrativo conceitual:

```text
DCO / OSCILLATOR  →  MIXER  →  FILTER LPF24  →  ADSR / AMP  →  DELAY (SESSÃO)
                                   ↑
                    LFO / MODULATION → destinos compatíveis
```

A ordem acima representa a organização ergonômica da interface; a topologia real de áudio permanece inalterada dentro do motor AMY/P4my.

## 2. Barra superior e Patch Browser

- **Seletor de modo** (`AMY Studio Legacy` vs `P4my Reference · Experimental`): alternância segura com `dispose()` completo do backend inativo.
- **Start Audio / Stop / Panic Esc**: inicialização sob demanda do AudioContext + Worker + AudioWorklet. `Esc` sempre dispara Panic imediato e invalida controles coalescidos pendentes.
- **Filtro de família**: `Todas`, `Juno` (IDs `0–127`), `FM` (IDs `128+`).
- **Categoria Juno**: espelha as categorias de `smk-p4/components/amy_runtime/factory_catalog.inc` (`Brass`, `Strings`, `Pads`, `Bass`, `Leads`, `Piano`, `ElectricPiano`, `Organ`, `Plucks`, `Percussion`, `FX`) em tabela local separada (`juno-editorial-tags.mjs`). Nenhum ID factory é alterado.
- **Navegação**: busca textual, botões `←` / `→` e seletor com banco (`JUNO A` = `0–63`, `JUNO B` = `64–127`).
- **Indicador de alterações não salvas**: ponto laranja ao lado do patch ativo e contador `N patch · M sessão`.
- **Restaurar patch**: restaura todos os overrides manuais do patch ativo (`clearAll`).
- **Comparação A/B**: exibida honestamente como `A/B: ABI v1` porque `edit::State.compare` do firmware ainda não está exposto na ABI congelada v1. Não existe A/B fictício no frontend.

## 3. Módulos Juno

### DCO / Oscillator
- **Chips de disponibilidade**: refletem em tempo real a disponibilidade reportada por `p4my_parameter_state` (`Main`, `Sub`, `Noise`, `PWM`, `LFO`).
- **PWM (`24`)**: largura de pulso (`5–95%`). Exibido de forma discreta como `N/D neste patch` quando não exposto pelo patch materializado (ex.: Juno #0).
- **Detune (`25`)**: afinação fina bipolar (`-100..+100 cents`).
- Formas de onda não expõem seletores artificiais porque o contrato v1 não oferece troca direta de forma de onda do DCO.

### Mixer
- Quatro faders verticais: **Main (`21`)**, **Sub (`22`)**, **Noise (`23`)** e **Patch (`26`)** (`0–100%`).
- Knob bipolar compacto: **Pan (`27`)** (`-64..+63`, centro em `0`).

### Filter · LPF24 (correção `candB`)
- Knobs de destaque: **Cutoff (`0`)** com curva **logarítmica** (`20–18.000 Hz`) e **Resonance (`1`)** (`0,1–2,0`).
- Knobs secundários: **Env Amt (`19`)** (`-11..+11 oct`) e **Keytrack (`20`)** (`0–200%`).
- **Visualização LPF24**: curva de magnitude calculada diretamente a partir dos coeficientes exatos de `dsps_biquad_gen_lpf_f32` (`src/filters.c`) em cascata dupla (`24 dB/oct`, `48 kHz`), com eixo logarítmico (`20 Hz–20 kHz`), amplitude em dB (`-36..+24 dB`), linha de cutoff, marcador tracejado do pico de envelope, ponto de pico ressonante e chips de modulação (`EG`, `KT`, `LFO`, `CC1`). É explicitamente rotulada como **modelo estático** antes das modulações dinâmicas por voz.

### Envelope ADSR
- Quatro faders verticais: **Attack (`2`)** (`1–8.000 ms`), **Decay (`17`)** (`1–30.000 ms`), **Sustain (`18`)** (`0–100%`, nível), **Release (`3`)** (`1–8.000 ms`).
- **Curva ADSR interativa**: usa exatamente a fórmula `ENVELOPE_NORMAL` de `src/envelope.c` (`EXP_RATE = -4,328085`). O trecho **Sustain** representa nível (duração visual ilustrativa), e a escala temporal é comprimida logaritmicamente para manter os quatro estágios legíveis.
- **Alças arrastáveis**: Attack (tempo), Decay/Sustain (tempo + nível) e Release (tempo) enviam alterações diretamente pelo backend e contrato v1, sem estado paralelo.

### LFO
- **Rate (`48`, curva logarítmica, `0,1–20 Hz`)** e **Depth (`49`, `0–100%`)**.
- Seletores em pills para **Onda (`50`)**: `Sine`, `Triangle`, `Saw down`, `Saw up`, `Pulse`.
- **Destino (`51`)**: filtrado dinamicamente pela máscara `state.options` retornada pelo runtime.
- **Pré-visualização de onda**: explicitamente **estática** (a fase real do LFO não é exposta pelo runtime).

### Modulation
- Faixa de fluxo em tempo real: `SOURCE ──(AMOUNT · POLARITY)──▶ DESTINATION`.
- **Enable (`52`)** com switch LED, **Amount (`55`, `-100..+100%`)**, pills de **Source (`53`)**, **Destination (`54`)** e **Polarity (`56`)**. Respeita estritamente a rota única suportada pelo firmware.

### FX & Performance
- **Patch (persistido em V2)**: `Velocity sensitivity` (`28`).
- **Sessão · Delay (fora do V2)**: `Time` (`64`), `Fdbk` (`65`), `Mix` (`66`).
- Chorus, Reverb, EQ e Delay Sync permanecem fora da interface principal por não integrarem o Parameter Contract v1.

## 4. Controles físicos, teclado e atalhos

| Ação | Comportamento |
| --- | --- |
| Arrastar knob/fader | Ajuste contínuo com coalescência (16 ms) e flush no `pointerup` |
| `Shift` + arraste ou setas | Ajuste fino (`0,1×`) |
| Duplo clique / `Backspace` / `Delete` | Restaura parâmetro ao valor original/padrão |
| Campo numérico | Edição exata com envio imediato (`Enter` ou `Tab`) |
| Botão `↺` | Restauração individual explícita |
| Setas / `PageUp` / `PageDown` / `Home` / `End` | Navegação por teclado acessível (`role="slider"`) |
| `QWERTY` (`A W S E D F T G Y H U J K O L P`) | Notas no canal local 15 (ignorado quando foco está em inputs, sliders, switches ou radios) |
| `Esc` | Panic imediato |

## 5. Presets V2 de 160 bytes

O editor preserva integralmente o codec V2 de 160 bytes (`p4my_save_overrides_v2` / `p4my_restore_overrides_v2`):
- **Exportar V2**: envelope JSON versionado (`.p4v2.json`).
- **V2 .p4v2**: registro binário bruto de 160 bytes.
- **Importar V2**: exibe pré-visualização com validação de comprimento, CRC32, ROM, `patchId` e família antes de confirmar. Arquivos `.s3p` / JSON legados são rejeitados explicitamente sem tradução silenciosa.
- **Limitações**: parâmetros de sessão (`64–66`), Chorus, Reverb e EQ ficam fora do registro V2; o modo denso (`>25` overrides) quantiza tempos de envelope OP em `1/16 ms` e escalares em `0,01`.

## 6. Uso em telas menores (`800×480`)

Abaixo de `840 px`, o editor exibe abas contextuais (`Todos`, `DCO / Mixer`, `Filtro`, `ADSR`, `LFO / Mod`, `FX / Perf`) e um botão **Teclado** para recolher/expandir as teclas virtuais mantendo acesso a todos os controles de performance e Panic.
