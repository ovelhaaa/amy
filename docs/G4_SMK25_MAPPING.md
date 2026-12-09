# G4 · Mapa SMK25

Contrato no código e no teste sintético. A confirmação de USB VID/PID `4353:4B4D`, cabo 0, canal dos knobs 1 e canal dos pads 10 requer o SMK25 físico.

| Knob | CC A / B | GRAIN | SAMPLE | SHAPE |
| --- | --- | --- | --- | --- |
| K1 | 21 / 29 | Position | Region Start | Attack |
| K2 | 22 / 30 | Size | Region End | Release |
| K3 | 23 / 31 | Density | Pitch | Jitter |
| K4 | 24 / 32 | Spray | Size Spread | Spread Mode |
| K5 | 25 / 33 | Pitch Spread | Root Note | Scheduler |
| K6 | 26 / 34 | Scan Speed | Reverse Probability | Pitch Mode |
| K7 | 27 / 35 | Stereo Spread | Edge Mode | Gain |
| K8 | 28 / 36 | Texture | Interpolation | Energy |

SAMPLE usa os destinos granulares existentes, com região e raiz editáveis. SHAPE usa destinos secos do núcleo. O nome e os destinos permitem introduzir MOD / FX quando os efeitos tiverem qualificação.

No modo MUSIC, os pads A e B são mensagens de notas no engine GRAIN e passam pela política musical do Runtime. No modo GRAIN CONTROL, 36–43 seguem musicais e 44–51 passam ao mapa abaixo. Os perfis existentes de AMY e PCM permanecem em uso ao sair de GRAIN.

| Pad B | Nota | Ação |
| --- | --- | --- |
| 1 | 44 | Página GRAIN |
| 2 | 45 | Página SAMPLE |
| 3 | 46 | Página SHAPE |
| 4 | 47 | REC / STOP, quando o codec de captura estiver disponível |
| 5 | 48 | Freeze |
| 6 | 49 | Reverse |
| 7 | 50 | Play / liberar audição |
| 8 | 51 | Hold / Release |
