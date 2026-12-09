# G0 — Validação de hardware

## Identidade e roteamento

A documentação herdada identifica a unidade de referência do P4SDM como
JC4880P443C_I_W / JC-ESP32P4-M3, silício ES 1.3. A tarefa usa o nome
JC4880P433. O silício e o perfil LCD não provam o código e a revisão da PCB
da unidade a qualificar. Registrar a etiqueta do módulo, serigrafia da PCB
e a folha de esquema correspondente antes de vincular o codec.

| Item | Evidência e pendência |
| --- | --- |
| I²C | O código de placa usa I2C0, SDA GPIO7 e SCL GPIO8 para GT911. O esquema da variante JC4880P443C_I_W compartilha o barramento com o ES8311 e mostra CE com pull-down R1 de 10 kΩ. O endereço de 7 bits de referência é 0x18. Verificar o strap, ACK e ID na unidade. Reutilizar o handle do master existente, sem reinstalar o barramento nem usar endereço deslocado na API IDF. |
| ADC e clocks | O esquema de referência indica MCLK13, BCLK12, LRCK10 e ADC DOUT9 (entrada no P4). O GPIO48 é sentido P4 → codec, portanto fica fora do RX. Proposta: P4 mestre e codec escravo Philips, 48 kHz e 16 bits com dois slots, selecionando em software o slot ativo de ADC após inspeção. Com slots de 16 bits e MCLK ×256, verificar LRCK de 48 kHz, BCLK de 1,536 MHz e MCLK de 12,288 MHz, além da fase Philips e da seleção do slot. |
| Amplificador e mic | A folha do NS4150 mostra pull-down R19 em PA_CTRL e a tabela do BSP associa o sinal ao GPIO11. Confirmar polaridade e estado de repouso na unidade antes de tocar no GPIO. As folhas 01/05 ligam a cápsula analógica MSM381 a MIC1P/MIC1N e mostram alimentação pela rede ADC_MICBIAS12 a partir do ADCVREF via R16. Confirmar continuidade e bias na PCB real, usar entrada analógica e ajustar ganho conservador com RMS, DC e clipping. |
| I²S coexistente | O P4 tem três controladores I²S de alta potência. Ler o controlador real do TX de `i2s_channel_get_info()` em uma instrumentação de bancada e reservar outro de forma explícita. As instâncias usam clocks próprios, com a mesma taxa nominal. Captura de mic para RAM não requer sincronismo amostra a amostra com TX. |
| Conflitos | Na variante de referência o DAC externo GPIO50/51/52 fica fora do grupo ES8311. LCD MIPI/DSI, GT911, USB HS0 de bancada e SDMMC não reclamam os clocks candidatos. GT911 compartilha I²C, logo testar touch sob atividade de controle do codec. SD da variante usa GPIO39–44 e LDO4, enquanto DSI usa LDO3. Confirmar essas verificações na placa antes de montar SD. |
| Driver | O projeto já usa o driver padrão I²S de ESP-IDF 5.5.2. O ES8311 pode usar o componente Espressif `esp_codec_dev` em modo ADC com controle I²C moderno. O G0 implementa o adapter RX com IDF e deixa o registro/ativação do codec condicionado à revisão, ao caminho analógico e à seleção de slot. Nenhuma dependência foi adicionada. |

Fontes: [configuração DAC da bancada](../smk-p4/docs/pcm5102_wiring.md),
[modelo Guition](https://www.guition.com/model-selection),
[pacote oficial Guition](https://pan.jczn1688.com/directlink/1/HMI%20display/JC4880P443C_I_W.zip),
[folha de codec/SD](https://github.com/ultramcu/guition-jc4880p443c-i-w/blob/master/schematic/01-audio-es8311_sd-card_wifi-antenna.webp),
[folha do amplificador](https://github.com/ultramcu/guition-jc4880p443c-i-w/blob/master/schematic/02-speaker_power-3v3_uart-input_battery.webp),
[folha do microfone/ADC](https://github.com/ultramcu/guition-jc4880p443c-i-w/blob/master/schematic/05-adc-mic.webp),
[IDF I²S P4](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32p4/api-reference/peripherals/i2s.html)
e [driver Espressif](https://github.com/espressif/esp-audio-dev/tree/main/esp_codec_dev).

## Build, flash e bancada

Usar Python/PlatformIO 6.1.18 e a configuração versionada. No Windows do
projeto, o executável também pode ser chamado por
`C:/.platformio/penv/Scripts/pio.exe`.

~~~powershell
python -m pip install platformio==6.1.18
pio run -d smk-p4 -e guition-editor-8
pio run -d smk-p4 -e guition-editor-8-capture-g0
pio run -d smk-p4 -e guition-editor-8-bench
pio run -d smk-p4 -e guition-editor-8-bench-capture-g0
powershell -ExecutionPolicy Bypass -File smk-p4/tests/run_host.ps1
~~~

O perfil editor normal conserva os gates elétricos desligados. Os perfis
bench pressupõem a montagem PCM5102 e a topologia USB da bancada
documentada. Confirmar pinagem, alimentação, VBUS e porta da P4, conservar
backup dos presets/NVS e registrar SHA-256 da imagem testada. A tabela de
partições e a política de gravação existentes se aplicam. Substituir
`<PORTA_P4>` pela porta conferida e executar uma imagem por vez.

~~~powershell
Get-FileHash smk-p4/.pio/build/guition-editor-8-bench/firmware.bin -Algorithm SHA256
pio run -d smk-p4 -e guition-editor-8-bench -t upload --upload-port <PORTA_P4>
pio device monitor --port <PORTA_P4> --baud 115200

Get-FileHash smk-p4/.pio/build/guition-editor-8-bench-capture-g0/firmware.bin -Algorithm SHA256
pio run -d smk-p4 -e guition-editor-8-bench-capture-g0 -t upload --upload-port <PORTA_P4>
pio device monitor --port <PORTA_P4> --baud 115200
~~~

O perfil G0 compilado publica `CAPTURE codec=unverified_board rx=unbound`
e zero amostras; isso é o resultado esperado até haver vínculo de placa.
Após a confirmação, o worker de captura deve inicializar ADC sem PA/DAC
onboard, reservar o RX e expor start/stop explícitos no diagnóstico. O
teste físico abaixo distingue as etapas que podem ser feitas com esse
firmware daquelas que dependem do vínculo.

| Ensaio | Procedimento e resultado esperado | Status |
| --- | --- | --- |
| 1. Baseline | Com bench sem captura, tocar e soltar acordes, sustentar, alternar UI e presets. Confirmar som estéreo, tempo consistente e ausência de notas presas. Registrar 60 s de referência em idle e 60 s sob carga. | NOT RUN |
| 2. Perfil G0 | Repetir no bench com captura compilada. Esperar `rx=unbound` no artefato atual e mesmas condições de áudio. Após vínculo, esperar codec identificado, RX inicializado e nenhum áudio de mic no DAC. | NOT RUN |
| 3. Captura + acordes | Gravar 1 s e 5 s enquanto mantém acordes de até oito vozes. Ao fim, 48.000 e 240.000 amostras sem timeout/overrun. Medir clocks e verificar o slot ativo. | NOT RUN |
| 4. LVGL | Durante 5 s de captura, alternar telas e ajustar parâmetro sem perder touch nem interromper áudio. | NOT RUN |
| 5. SMK25 | Tocar, soltar, usar sustain e alternar knobs/pads; desconectar, verificar Panic, reconectar e tocar novamente. | NOT RUN |
| 6. Voz/ambiente | Gravar silêncio, voz e uma fonte acima do nível nominal. Conferir que RMS/pico respondem à voz e que clipping conta somente saturação PCM16. Medir DC sem aplicar correção. | NOT RUN |
| 7. WAV | SD/FAT e exportação aguardam integração de storage. Quando disponível, conferir WAV mono PCM16 48 kHz, duração e audição fora da tarefa de áudio. | NOT RUN |
| 8. Ciclos e erros | 20 ciclos start/stop/reset, incluindo stop antes do limite. Simular falta de codec, memória ou clock na bancada apropriada. Nenhum bloco descontínuo deve ficar disponível como tomada completa. | NOT RUN |
| 9. Regressões | Combinar FX, Arp, Recall/Lock; verificar caudas, relógio e retenção por domínio. | NOT RUN |
| 10. Margens | Capturar antes/durante/depois os logs `CAPTURE`, `AUDIO`, `OUTPUT08`, `BOOT_STACK` e heap. Comparar render max/deadlines, refill, erro/timeout TX, overrun RX, heap interno/PSRAM, maior bloco e high-water das tarefas. | NOT RUN |

Meta de bancada: zero underruns observados. O firmware oferece indícios
como refill risks e deadlines, mas a contagem não substitui verificação
contínua via loopback/analisador externo no PCM5102. Registrar artefatos
audíveis, falhas e duração por ensaio. `block_max_us` é o tempo da chamada
de serviço, incluindo espera pelo RX e conversão; comparar o custo do
render com seus próprios contadores, não com o tempo de espera do RX.
Nenhum ensaio físico foi executado nesta entrega.
