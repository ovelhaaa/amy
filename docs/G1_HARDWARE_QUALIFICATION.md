# G1 — Qualificação física

A PCB precisa combinar com o [perfil G0.1](G01_HARDWARE_QUALIFICATION.md).
Confirme PCM5102, USB/VBUS e porta USB Serial/JTAG antes de gravar.
Os ensaios desta tabela estão **NOT RUN**. Registre PASS, FAIL ou BLOCKED
com causa e anexe logs, SHA-256 e identificação da PCB.

~~~powershell
pio run -d smk-p4 -e guition-editor-8-bench-sample-g1
Get-FileHash smk-p4/.pio/build/guition-editor-8-bench-sample-g1/firmware.bin
pio device list
pio run -d smk-p4 -e guition-editor-8-bench-sample-g1 -t upload --upload-port COMxx
pio device monitor --port COMxx --baud 115200 --echo --eol LF
~~~

Substitua COMxx pela porta confirmada e faça upload somente após autorização.
Para preparar o cartão FAT, copie os WAVs de referência em `smk-p4/tests/fixtures/g1` para `/P4my/samples/` preservando os arquivos atuais.

| Etapa | Ensaio e resultado esperado | Status |
| --- | --- | --- |
| AMY | Ligue em AMY. Compare saída, sustain, presets, Arp e FX com a G0.1 nas mesmas condições. | NOT RUN |
| Fixture | Envie `sample fixture`, aguarde `sample info` e envie `sample play`. Ouça C4 e use `sample stop` durante a tomada. | NOT RUN |
| SD | Envie `sample list`, `sample files` e `sample load 1` com índice correto. Confira nome/taxa e escute o WAV em `sample play`. Compare canais de stereo.wav. | NOT RUN |
| MIDI | Toque a fundamental e ±1 oitava no SMK25. Cheque release, sustain, bend e prioridade monofônica. Gire os CC21–28 dos dois lados do alvo e confira pickup. O Banco B não deve oferecer FX PCM. | NOT RUN |
| Troca | Alterne entre AMY e PCM com notas, Arp ou pads ativos. Verifique retorno do patch, ausência de notas presas e resposta ao Panic. Repita com parada/desconexão do SMK25. | NOT RUN |
| Última tomada | Após qualificar ES8311, use `rec start`, `rec stop`, `sample recording`, `sample play`. Teste descarte enquanto retido e depois de `sample unload`. | NOT RUN |
| Remoção SD | Remova durante importação em cartão de teste. Confira erro e preservação da fonte residente. Repita sem cartão e com WAV acima do limite. Use fixture em seguida. | NOT RUN |
| LVGL | Opere o painel SAMPLE, teste catálogo, navegação, sliders, reverse e ciclos de abrir/fechar durante reprodução. | NOT RUN |
| Desempenho | Registre heap/maior bloco, DMA, PSRAM, stack, render médio/máximo, deadlines e `OUTPUT08` para G0.1, G1 desligada, AMY, PCM, troca e importação. Confirme PCM5102 em loopback durante 30 min. | NOT RUN |

`engine status` e `sample info` mostram ativo e pedido (0 AMY, 1 PCM), geração, referência,
bytes, posição e razão. `sample files` mostra estado do cartão e tempo
da última operação. `sample root 60`, `sample reverse 1` e `sample gate 0`
configuram fundamental, reverse e one-shot. `engine amy` retoma o AMY.
