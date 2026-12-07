# G0.1 — Qualificação em bancada

Os ensaios abaixo estão **NOT RUN**. Registre revisão da PCB, firmware,
hash, alimentação, cartão, porta USB e resultado por linha. Use PASS
para ensaio executado e aprovado, FAIL para divergência observada e BLOCKED
quando faltar um pré-requisito identificável.

## Preparação e identificação das imagens

Confirme a serigrafia e as folhas do esquema com a tabela de
[vínculo elétrico](G01_CODEC_BINDING.md), inclusive mic analógico,
PA, LDO4 do SD e os pinos PCM5102 da sua bancada. Confira a variante
USB, a alimentação/VBUS do SMK25 e a porta USB Serial/JTAG do P4.
Use cartão FAT de teste com os arquivos guardados em backup e deixe
a saída onboard sem uso. Registre inicialmente o som de linha do
firmware original com os mesmos cabos, ganho e patch.

No Windows, `pio` pode ser chamado por
`C:/.platformio/penv/Scripts/pio.exe`. Execute a partir da raiz.

~~~powershell
pio run -d smk-p4 -e guition-editor-8-bench
pio run -d smk-p4 -e guition-editor-8-bench-capture-g01
python smk-p4/tests/check_blueprint_build.py --voices 8 --sound-library --unified-engine --harmony --full-factory --sound-editor --musical --environment guition-editor-8-bench-capture-g01
Get-FileHash smk-p4/.pio/build/guition-editor-8-bench-capture-g01/firmware.bin -Algorithm SHA256
pio device list
~~~

Na imagem normal, o gate de captura física deve estar ausente do
`config/sdkconfig.h`. Na imagem de bancada G0.1, deve aparecer com valor 1.
O perfil G0 `guition-editor-8-bench-capture-g0` continua disponível no commit
`5153032c` para a comparação histórica. Faça upload somente após confirmação
do perfil e autorização para a porta identificada. Substitua `COMxx`.

~~~powershell
pio run -d smk-p4 -e guition-editor-8-bench-capture-g01 -t upload --upload-port COMxx
pio device monitor --port COMxx --baud 115200 --echo --eol LF
~~~

Aguarde o boot antes de enviar comandos. O retorno esperado inclui
`AUDIO ... I2S_PRODUCING`, `OUTPUT08` e `CAPTURE state=IDLE codec=ESP_OK
rx=ESP_OK`, com IDs RX/TX distintos. Em `UNAVAILABLE`, leia `codec` e
`rx`. `ESP_ERR_NOT_FOUND` pode indicar codec ausente ou controlador RX
indisponível, conforme o campo. `ESP_ERR_INVALID_RESPONSE` em codec indica
ID ou configuração inesperados. `ESP_ERR_NO_MEM` indica falha de admissão
ou de alocação. Capture o boot completo para diagnóstico.

## Ensaios

| Ensaio | Procedimento e observação esperada | Status |
| --- | --- | --- |
| Identidade | Confirme o código da PCB, esquema, SDA/SCL e 0x18 de 7 bits. Acompanhe ACK e leitura 83:11 em FD/FE com analisador I²C, sem anexar outro master. Verifique PA baixo e saída PCM5102 tocando. | NOT RUN |
| Clocks e slot | Envie `rec length 5` e `rec start`. Durante captura, meça LRCK 48 kHz, BCLK 1,536 MHz, MCLK 12,288 MHz, polaridade Philips e o slot de ASDOUT que varia com a voz. Compare o LRCK TX com o RX e anote ambos. Se o slot útil for direito, habilite `CONFIG_SMKP4_CAPTURE_ADC_RIGHT_SLOT=y` no fragmento de perfil para uma nova configuração e confirme o header efetivo. | NOT RUN |
| Silêncio | Envie `rec discard`, `rec length 1`, `rec start`. Aguarde COMPLETE e 48.000 frames. Observe RMS baixo e estável, sem clipping, timeout ou overrun. Registre o piso de ruído real. | NOT RUN |
| Voz e Stop | Descarte, selecione 5 s, envie `rec start`, fale e envie `rec stop` antes do limite. Espere COMPLETE com 0 < frames < 240.000 e pico/RMS acima do silêncio. Se necessário ajuste `rec gain 12` ou `rec gain 24` para a próxima tomada. | NOT RUN |
| Limiar e percussão | Descarte e envie `rec arm 600`, aguardando ARMED em silêncio. Sustente voz até cruzar duas janelas. Repita com som percussivo e compare com `rec start` antecipado. Um impulso curto pode exigir modo manual. | NOT RUN |
| AMY sob gravação | Registre 60 s de PCM5102 em loopback antes e durante capturas repetidas. Toque acordes de oito vozes, sustain, FX e Arp. Procure artefatos, notas presas e variação dos contadores de prazo/refill/TX. | NOT RUN |
| Touch simultâneo | Durante um take de 5 s, navegue e altere macros pelo touch. Repita `rec init` em repouso enquanto opera o touch. Confira resposta do GT911 e que a saída continua. | NOT RUN |
| SMK25 simultâneo | Durante captura, toque, solte, mova knobs, teste sustain e pitch. Desconecte, verifique Panic musical, reconecte e volte a tocar. Confirme o WAV dessa sessão. | NOT RUN |
| SD e audição | Insira o cartão, execute `rec sd` e depois `rec save` com tomada válida. Aguarde `CAPTURE_SAVED` antes de retirar o cartão. Abra o WAV no computador e escute a voz/ataque. Confirme mono, 16 bits, 48 kHz, duração frames/48.000 e PCM sem transientes inesperados. Salve de novo e compare o hash do primeiro arquivo. | NOT RUN |
| SD ausente, cheio e remoção | Em cartão de teste, faça gravação com slot vazio e tente `rec save`. Repita com volume cheio e, em ensaio separado, removendo durante exportação. Aguarde retorno de SD, confira ausência de sucesso indevido e preserve a tomada. Reinsira o cartão utilizável e salve a mesma geração. Confira arquivos anteriores e possíveis `.TMP`. | NOT RUN |
| Recuperação | Execute 20 ciclos alternando Start, Stop, Cancel, Save e Discard. Após falha, use `rec cancel` ou `rec discard` e, se necessário, `rec init`. Um erro espontâneo de captura deve ficar sem tomada válida. | NOT RUN |
| Estabilidade | Mantenha 30 min de uso alternando toque, SMK25, gravação e exportação. Repita em partida fria. Use o mesmo patch/carga nas imagens comparadas. | NOT RUN |

Para o WAV, um parser independente fornece os parâmetros.

~~~powershell
python -c "import sys,wave; w=wave.open(sys.argv[1]); print(w.getparams()); print(w.getnframes()/w.getframerate())" X:/P4my/recordings/REC_0001.WAV
~~~

Para o ensaio de recursos, guarde logs de firmware original, G0 e G0.1
desabilitado, em espera, gravando e exportando. Capture `BOOT_HEAP` e
`BOOT_STACK`, heap interno livre/mínimo/maior bloco, heap DMA, PSRAM,
`render_avg_us`, `render_max_us`, `render_deadlines`, `OUTPUT08`,
`CAPTURE` e `CAPTURE_SD`. Compare incrementos de erros e riscos com a
captura de referência no analisador externo. O valor `max_block_us`
inclui espera pela DMA RX. O prazo de render TX continua 5.333 µs.
Durante um save breve, o estado `busy` pode passar entre duas leituras.
A saída analógica contínua e os clocks efetivos são critérios de bancada.
