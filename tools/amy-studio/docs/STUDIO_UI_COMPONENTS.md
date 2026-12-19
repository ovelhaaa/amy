# P4my Studio — Biblioteca de Componentes UI Reutilizáveis (E3)

Os componentes do modo **P4my Studio Reference** ficam organizados em `tools/amy-studio/js/ui/controls/` e consomem diretamente os descritores do **Parameter Contract v1** (`61` parâmetros: `58` de patch + `3` de sessão), sem tabelas paralelas de domínios ou estado de áudio duplicado.

## 1. Módulos

| Arquivo | Responsabilidade | Dependência DOM |
| --- | --- | --- |
| `parameter-math.mjs` | Curvas log/linear, stepping fino, formatação pt-BR, decodificação de bitmask de enum, matemática exata de `FILTER_LPF24`, `ENVELOPE_NORMAL` e formas de onda LFO | Nenhuma (testável em Node) |
| `param-controls.mjs` | Controles reutilizáveis (`RotaryKnob`, `VerticalFader`, `HorizontalSlider`, `EnumSelector`, `ToggleControl`), `OverrideIndicator`, `ResetControl`, `ValueDisplay` e tooltip semântico | Sim |
| `synth-visualizers.mjs` | Visualizadores SVG leves (`FilterResponseView`, `AdsrEnvelopeView`, `LfoWaveView`) com supressão de redraw quando entradas não mudam | Sim (SVG) |
| `juno-editorial-tags.mjs` | Mapeamento local separado de categorias Juno (`factory_catalog.inc`) para os IDs `0–127` | Nenhuma |

## 2. Interface comum de controle

Todos os widgets criados em `param-controls.mjs` expõem:

```js
{
    el,         // Elemento DOM raiz com data-param-id e data-param-key
    descriptor, // Descritor original do Parameter Contract v1
    update({ state, request, accepting, hasSnapshot }),
    destroy()
}
```

### Estados visuais padronizados

- `.is-overridden`: ponto e borda laranja claro (`override` ativo no patch ou parâmetro de sessão alterado).
- `.is-pending`: ponto e borda âmbar (`Aguardando envio` ou `Aguardando confirmação` conforme `ParameterRequestTracker`).
- `.is-error`: ponto e borda vermelha (`lastAck.ok === false` e sem intenção mais nova pendente).
- `.is-unavailable`: opacidade reduzida e controles desabilitados (`hasSnapshot && !state`).
- `.is-session`: borda/identificação tracejada diferenciando parâmetros não persistidos em V2 (IDs `64–66`).

### Acessibilidade e compatibilidade

- `RotaryKnob` e `VerticalFader`: `role="slider"`, `aria-valuemin`, `aria-valuemax`, `aria-valuenow`, `aria-valuetext`, `aria-orientation` (vertical no fader), `tabindex` dinâmico, setas + `Shift` fino + `PageUp`/`PageDown` + `Home`/`End` + `Backspace`/`Delete` (reset).
- `ToggleControl`: `<input type="checkbox" role="switch" aria-checked>`.
- `EnumSelector`: `mode="pills"` usa `role="radiogroup"` + `role="radio"`; `mode="select"` usa `<select>` nativo (ex.: algoritmo FM `1–32`).
- Todos os controles numéricos preservam `<input type="number" class="p4-param-exact">` e botão `.p4-param-reset` dentro de `[data-param-id="<id>"]` para entrada numérica exata e compatibilidade com testes de integração.

## 3. Matemática dos visualizadores

### `computeLpf24Response(cutoffHz, resonance, sampleRate = 48000, freqs)`
Espelha `dsps_biquad_gen_lpf_f32` em `src/filters.c`:
- Clamps: `f ∈ [0.0001, 0.45]`, `q ∈ [0.51, 8.0]`.
- Taper de ressonância acima de `f = 0.38`: `q = 0.51 + (q - 0.51) * (0.45 - f) / 0.07`.
- Piso angular: `w0 = max(0.01 / (2π), f)`.
- Dois estágios idênticos em cascata (`FILTER_LPF24`): `|H24(jω)| = |H1(jω)|²`, portanto `dB = 20 · log10(|H1(jω)|²)`.

### `computeAdsrCurvePoints({attackMs, decayMs, sustainPct, releaseMs}, options)`
Espelha `ENVELOPE_NORMAL` em `src/envelope.c`:
- `EXP_RATE = -4.328085`, `OVERSHOOT = 1 / (1 - 2^EXP_RATE)`.
- `curve(v0, v1, t) = v0 + (v1 - v0) * OVERSHOOT * (1 - 2^(EXP_RATE * t))`.
- Pesos horizontais comprimidos por `max(0.28, log1p(ms / 20))` para A/D/R e largura fixa ilustrativa (`22%`) para o patamar de **Sustain**.

### `computeLfoWavePoints(waveIndex, depthPct, rateHz, options)`
Gera polilinhas SVG estáticas para as 5 formas de onda do contrato (`Sine`, `Triangle`, `Saw down`, `Saw up`, `Pulse`), ajustando a quantidade visual de ciclos (`1/2/3`) por faixa de frequência e marcando visualmente amplitude `0%` como linha fantasma.

## 4. Arquitetura de performance

- **Atualização incremental**: `P4myEditorView.updateAll()` atualiza somente os `changedIndices` entregues pelo snapshot delta do Worker.
- **Coalescência via `requestAnimationFrame`**: `paintJunoVisualizers()` agenda no máximo 1 redraw SVG por frame e ignora completamente eventos MIDI/notas ou parâmetros fora de `VISUALIZER_WATCH_IDS`.
- **Chave de memoização**: cada visualizador compara uma chave compacta de entrada (`lastKey`) antes de recalcular caminhos SVG.
- **Telemetria integrada**: `editorView.metrics()` reporta contagem, média e máximo de `domUpdate` e `SVG visualizer` no painel recolhível de Diagnósticos.

## 5. Reúso previsto para E4 (FM Sound Designer)

Na E4, os mesmos `RotaryKnob`, `VerticalFader`, `HorizontalSlider`, `EnumSelector`, `ToggleControl`, `ParameterRequestTracker` e padrões SVG podem ser reutilizados diretamente para operadores `OP1–OP6`, envelopes DX7 e diagramas de algoritmos FM `1–32`.
