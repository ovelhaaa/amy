# G0.1 — Vínculo ES8311 no P4my

A base é a [PR #49](https://github.com/ovelhaaa/amy/pull/49), ainda em
revisão, no commit `5153032c`. Sua branch de destino está em `dd3e7b7e`
e a branch do splash tem histórico divergente. Esta etapa fica em
`smk-p4`. O `specs.md` descreve o produto ESP32-S3 anterior, enquanto
o pedido atual especifica ESP32-P4. A integração aproveita os limites
de tempo real do repositório e mantém o AMY como dependência.

## Perfil elétrico

`guition-editor-8-bench-capture-g01` seleciona
`CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W`. A opção padrão é desligada,
inclusive nas imagens G0. A seleção identifica uma placa de referência
e exige confirmação da serigrafia, revisão, esquema e alimentação na
unidade real antes do upload.

| Sinal | Roteamento de referência |
| --- | --- |
| I²C | Bus existente do GT911, GPIO7/8, ES8311 em 0x18 de 7 bits |
| MCLK / BCLK / LRCK | GPIO13 / 12 / 10 |
| ASDOUT | GPIO9, do codec para o P4 |
| DSDIN | GPIO48, sem saída configurada pelo worker |
| PA | GPIO11 em nível baixo no perfil opt-in, com pull-down na placa de referência |
| PCM5102 | GPIO50/51/52 no perfil bench vigente |
| SDMMC | Slot 0, CLK43, CMD44, D0–D3 em 39–42, LDO VO4, 3,3 V |

O P4 fornece os clocks do RX, com Philips, estéreo de 16 bits, 48 kHz,
BCLK nominal de 1,536 MHz e MCLK nominal de 12,288 MHz (×256). A aplicação
extrai um único slot. O candidato começa pelo esquerdo. Habilitar
`CONFIG_SMKP4_CAPTURE_ADC_RIGHT_SLOT` após inspeção, quando necessário.
Clocks e taxas efetivos exigem instrumentação da PCB. RX e TX têm domínios
de clock separados. A gravação em PSRAM é independente do alinhamento entre
eles. Monitoramento ou resampling futuro exigirá tratar deriva e latência.

## Escolha do driver

O componente oficial [espressif/esp_codec_dev 1.5.11](https://components.espressif.com/components/espressif/esp_codec_dev/versions/1.5.11/readme)
usa Apache-2.0. É uma dependência P4 pinada, mantida pela Espressif e
validada para compilação com IDF 5.5.2. O código do firmware usa apenas
a interface de baixo nível do ES8311, delegando ao componente a sequência
ADC, formato e coeficientes de clock. O RX continua no driver IDF da G0.
O driver avulso `espressif/es8311` foi avaliado e o próprio registro
Espressif aponta para `esp_codec_dev`. A 1.6.2 introduz contagem de
referências no enable. No caminho de falha após adquirir a referência,
`enabled` pode ficar falso e `enable(false)` retornar sem soltá-la.
A 1.5.11 evita esse estado e suspende o codec no fechamento.

A interface I²C fornece ao driver um dispositivo de 100 kHz no barramento
moderno já inicializado pela placa. O wrapper preserva a primeira falha
por operação porque `set_fs` do driver não propaga todos os erros das
transações. Inicialização verifica ACK, CHIP_ID1/2 (83:11), formato,
modo escravo, entrada analógica e DAC em power-down. O caminho selecionado
é ADC analógico MIC1P/MIC1N, sem referência DAC no slot de captura. O ganho
do driver em REG16 admite 0–42 dB em passos de 6 dB. O valor inicial é 18 dB.
O driver recebe PA desabilitado, e o GPIO da placa fica baixo. O RX só
enche DMA durante gravação ou espera pelo limiar.

## Coexistência I²S e falhas

`Pcm5102Output` lê o controlador real com `i2s_channel_get_info`.
No pipeline unificado, o dono do TX publica esse valor junto da sinalização
de boot, antes do primeiro snapshot do Audio Owner. O worker tenta uma
reserva RX explícita fora do TX e recusa conflito entre os pinos PCM5102
configurados e os pinos exclusivos do perfil de captura. O fluxo PCM
permanece a 48 kHz, 256 frames e 5,333 ms por bloco, com o mesmo writer TX,
prioridades e política de refill. O core AMY não foi modificado.

O RX tem quatro descritores de 256 frames. O IDF 5.5.2 zera a referência
ao descritor corrente em `i2s_channel_disable` e reseta a fila RX em
`i2s_channel_enable`. O callback de overrun usa uma flag atômica por
controlador em RAM estática. Em uma falha de teardown do driver, a flag
continua válida para a interrupção. Cada novo start limpa a flag. O
gravador invalida a tomada quando há timeout, overrun, leitura não
alinhada ou falha no stop. `rec init` permite repetir a inicialização
depois de soltar a tomada e de encerrar o RX anterior.

Fontes primárias para conferência.

- [Esquema Guition da variante de referência](https://github.com/ultramcu/guition-jc4880p443c-i-w/blob/master/schematic/01-audio-es8311_sd-card_wifi-antenna.webp)
- [Esquema Guition do amplificador](https://github.com/ultramcu/guition-jc4880p443c-i-w/blob/master/schematic/02-speaker_power-3v3_uart-input_battery.webp)
- [Datasheet Everest rev. 10, registradores e formato](https://download.kamami.pl/p1199750-ES8311.DS.pdf)
- [Fonte ES8311 da versão pinada](https://github.com/espressif/esp-adf/blob/73befa9ebffdd6e5065b7145329f115910e13ab5/components/esp_codec_dev/device/es8311/es8311.c)
- [IDF 5.5.2, implementação de filas e DMA de I²S](https://github.com/espressif/esp-idf/blob/v5.5.2/components/esp_driver_i2s/i2s_common.c)

[Resultados de software](G01_TEST_RESULTS.md) · [Qualificação física](G01_HARDWARE_QUALIFICATION.md)
