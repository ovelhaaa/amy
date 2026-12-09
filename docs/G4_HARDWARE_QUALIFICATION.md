# G4 · Qualificação física

Plataforma alvo Guition ESP32-P4, touchscreen 800 × 480, PCM5102A externo, ES8311, MicroSD e SMK25. Use a revisão, os pinos e o VBUS confirmados para a placa. Consulte o [roteiro G3](G3_HARDWARE_QUALIFICATION.md) para identificação da bancada e do perfil.

```powershell
pio run -d smk-p4 -e guition-editor-8-bench-granular-g3 -j 6
```

O firmware opera a 48 kHz, 256 frames e prazo de 5,333 ms. Registre máximos de DSP, pipeline e refill, deadlines, heap/PSRAM, stack e contadores de erro no início e no fim de cada ensaio. A taxa do host não representa o prazo físico da placa.

| Ensaio | Procedimento e observação esperada | G4 |
| --- | --- | --- |
| A | Inicialize PCM5102A, toque AMY, passe por PCM, navegue e verifique áudio/mapeamento estéreo e retorno a AMY. | NOT RUN |
| B | Carregue Fixture, toque uma nota e quatro notas. Sustente com Hold, congele, mova Position e solte Freeze. Escute continuidade e confira marcadores e saúde do pool. | NOT RUN |
| C | Ative GRAIN CONTROL. Use os pads B1–B3 e todos os knobs nos dois bancos. Cruze cada alvo e observe aquisição antes da mudança. Alterne perfil e confira pads A e B, velocity zero, CC64, bend, remoção/reconexão USB e liberação de notas. | NOT RUN |
| D | Com quatro emitters e grãos longos, altere Density e região enquanto navega rapidamente. Abra Diagnostics. Compare prazos, perdas, guard e folga de memória. Sob pressão, priorize sequência de blocos e ausência de underruns. | NOT RUN |
| E | Liste e carregue um WAV, remova o SD, tente carregar um item obsoleto e confirme o áudio da fonte anterior. Grave no ES8311, selecione tomada, tente descarte retido e exporte WAV. Recall de preset persistente ainda indisponível. | NOT RUN |
| F | Toque por 30 min alternando engines, Freeze, Hold, bancos, região e fontes. Acione Panic com fila cheia, desconecte USB e reconecte. Compare notas e contadores de refill e deadlines. | NOT RUN |
