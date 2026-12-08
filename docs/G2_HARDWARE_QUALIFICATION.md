# G2 · Qualificação na Guition

Todos os ensaios físicos abaixo estão **NOT RUN**. Registre PASS, FAIL ou BLOCKED, revisão da PCB, configuração, versão e hash. Confirme a Guition JC4880P443C_I_W, revisão, cabo USB Serial/JTAG, alimentação USB/VBUS e o caminho de saída PCM5102 conforme os perfis existentes de [G0.1](G01_HARDWARE_QUALIFICATION.md) e [G1](G1_HARDWARE_QUALIFICATION.md).

```powershell
pio run -d smk-p4 -e guition-editor-8-bench-sample-g2
Get-FileHash smk-p4/.pio/build/guition-editor-8-bench-sample-g2/firmware.bin
pio device list
pio run -d smk-p4 -e guition-editor-8-bench-sample-g2 -t upload --upload-port COMxx
pio device monitor --port COMxx --baud 115200 --echo --eol LF
```

Use COMxx apenas após confirmar a porta e obter autorização de gravação. Comece em quatro vozes no perfil seco. Para comparar uma e oito, selecione a opção de capacidade no menuconfig do mesmo ambiente, reconstrua e registre o novo hash. Trate oito como experimental. Faça a variante `guition-editor-8-bench-sample-g2-fx` em uma sessão de bancada separada.

| Ensaio | Passos e observação esperada | Status |
| --- | --- | --- |
| Fixture e SD | Envie `sample fixture`, `sample info` e `sample play`. Importe um WAV PCM16 por `sample list`, `sample files`, `sample load N`; confira duração, taxa, canais e waveform. Retire o SD e confira erro e preservação da fonte. | NOT RUN |
| ES8311 | Use `rec start`, `rec stop`, `sample recording` e `sample play`. Confira a tomada original, retenção e descarte depois de `sample unload`. Simule a ausência do codec e confirme que a fixture continua no caminho de saída. | NOT RUN |
| Notas | Em PCM, toque ±1 oitava da fundamental. Teste acordes maiores, menores, inversões, quatro notas e depois oito na imagem experimental. Repita com bend, velocity, sustain e retrigger. Use `sample info` para conferir vozes e roubos. | NOT RUN |
| Performance | Ative Harmony, Chord Assist, Arp, Sequencer e Harmonic Pads em ensaios separados. Acione um acorde dos pads sob carga, solte as teclas antigas e confirme que o acorde novo permanece audível. Desconecte o SMK25 sob sustain e reconecte. | NOT RUN |
| Editor e SK | Ajuste trim e loop pela tela e CCs. Confira pickup em ambos os bancos, playhead, Reverse, Ping-pong, loop com crossfade e edição durante notas. Compare Classic, SK 8 bits/9,38 kHz e Tone aberto/fechado. | NOT RUN |
| Troca/Panic | Alterne AMY → PCM → AMY com Delay e Reverb longos. Teste Play seguido de Stop ou Panic, e troca de fonte em acorde. Não deve reaparecer uma voz antiga. No perfil FX, confira canais, ganho, cauda, recuperação e ausência de realimentação. | NOT RUN |
| Stress | Durante 30 min, toque acordes e use USB, touch, LVGL e SD. Registre duração média/máxima por bloco, deadlines, refill/underruns, heap interno, maior bloco, PSRAM, stack, clipes e perdas MIDI. Exija zero underruns e margem observada abaixo de 5,333 ms nas condições registradas. | NOT RUN |

Comandos adicionais: `sample loop 0|1|2`, `sample gate 0|1`, `sample sk 0|1`, `sample cubic 0|1`, `sample curve 0|1`, `sample dither 0|1`, `sample saturation 0|1` e `sample knob N VALOR` (N de 1 a 16, valor de 0 a 127).
