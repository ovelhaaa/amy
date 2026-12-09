# G3.1 · Web MIDI e SMK25

O laboratório distingue teclas pressionadas, identidades sustentadas, pedal CC64 por dispositivo/canal e Hold global. O release ocorre quando o pedal daquele canal e Hold ficam ambos desligados. O DSP aplica bend por dispositivo/canal às vozes elegíveis, incluindo vozes sustentadas. Um Note On recebe o bend atual no próprio comando. Dois dispositivos usando o mesmo canal e nota recebem IDs e grupos de bend independentes. Um retrigger libera a identidade anterior antes de criar a nova. O worklet retorna admissão e as teclas exibem o estado confirmado pelo snapshot; a atualização visual ocorre a 10 Hz. A desconexão de uma entrada dispara Panic global. CC123 libera teclas pressionadas daquele dispositivo/canal respeitando sustain. CC120 dispara Panic.

| Banco | CC | Destinos K1–K8 |
|---|---|---|
| GRAIN | 21–28 | Position, Size, Density, Spray, Pitch Spread, Scan, Stereo Spread, Texture |
| MOTION | 29–36 | Pitch, Size Spread, Jitter, Reverse, Attack, Release, Gain, Compensation |

O pickup compara o valor do knob com o controle atual, incluindo o mapeamento logarítmico de Size. A aquisição ocorre por proximidade ou cruzamento. A interface informa banco, CC, destino, valor e pickup. Preset e importação limpam o estado de pickup. O perfil é experimental do laboratório e depende de confirmação no SMK25 físico. O teste Chrome injeta duas entradas MIDI simuladas e exercita pedal, bend, Hold, isolamento de canais/dispositivos, retrigger, CC29 e desconexão.
