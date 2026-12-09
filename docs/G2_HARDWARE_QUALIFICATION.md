# G2 · Qualificação na Guition

A matriz de qualificação completa continua **NOT RUN**. O ensaio serial parcial está registrado ao final. Registre PASS, FAIL ou BLOCKED, revisão da PCB, configuração, versão e hash. Confirme a Guition JC4880P443C_I_W, revisão, cabo USB Serial/JTAG, alimentação USB/VBUS e o caminho de saída PCM5102 conforme os perfis existentes de [G0.1](G01_HARDWARE_QUALIFICATION.md) e [G1](G1_HARDWARE_QUALIFICATION.md).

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

O console também aceita `sample loop 0|1|2`, `sample gate 0|1`, `sample sk 0|1`, `sample cubic 0|1`, `sample curve 0|1`, `sample dither 0|1`, `sample saturation 0|1` e `sample knob N VALOR` (N de 1 a 16, valor de 0 a 127). Em automação serial, aguarde a geração confirmada em `sample info` depois de Stop ou troca de engine antes de enviar novos comandos de sampler.

## Guition COM13 · Ensaio serial da fixture

Na revisão P4 v1.3, o worker inicializa o driver ESP-IDF de USB Serial/JTAG, associa o VFS ao driver e abre a entrada em modo não bloqueante. O VFS consulta a disponibilidade de bytes no ring RX do driver. Se a configuração do console falhar, o worker mantém a captura e a biblioteca disponíveis para a interface e registra o erro.

Em 08/12/2026, a imagem seca com SHA-256 `6b751856fdb1d3b809698d889f63821c190a477bfe3c7f3f410139a40f9ae67e` foi gravada somente em `0x10000`. A leitura independente conferiu a aplicação e confirmou a preservação do prefixo de 64 KiB, que contém bootloader, partições e NVS.

| Resultado | Ensaio |
| --- | --- |
| PASS | Boot, console RX, I²S e estado de repouso do ES8311 com `codec=ESP_OK rx=ESP_OK`. |
| PASS | Fixture residente C4 com 9.600 frames a 48 kHz, reprodução CLASSIC, Stop durante a reprodução, retorno ao AMY e descarregamento. |
| BLOCKED | A seleção SK respondeu ao console. As consultas não capturaram uma voz ativa em SK com Tone 0 ou 48, nem duas posições consecutivas para comprovar o reverse em CLASSIC na fixture curta. |
| FAIL | Na sessão com disparos CLASSIC, reverse e SK, 59 blocos excederam 5.333 µs e o máximo foi 5.943 µs. Na sessão isolada de SK o contador chegou a 36 e o máximo foi 5.989 µs. As duas sessões registraram zero erros de escrita e zero timeouts de I²S. Underruns de DMA estão sem medição. |
| NOT RUN | SMK25, acordes físicos, SD, gravação pelo microfone e audição da saída analógica. |

Os registros locais incluem `fixture-modes.log`, `fixture-sk.log` e o backup `before.bin` em `build/g2-console-board-20261208-150407/`. O teste deixou o AMY ativo e descarregou a fixture.
