# G0.1 — Captura de uma tomada e exportação

## Ownership e estados

O worker tem prioridade 3, sem afinidade, abaixo do USB e AMY (4) e da
saída PCM (6) nessa build. O core é escolhido pelo FreeRTOS. O worker
detém o codec, I²S RX, gravador, armazenamento de uma tomada e transações
SD. O console envia comandos por uma fila estática de oito entradas com
tentativa imediata e contador de descarte. Um mailbox separado publica
structs copiadas de status. O worker espera na fila em repouso e aguarda
DMA com timeout quando ativo. O Audio Owner nunca espera pelo worker.

- **UNAVAILABLE** durante falha de vínculo, ausência do codec ou RX.
- **IDLE** quando a captura está disponível e aguarda comando.
- **ARMED** enquanto o detector lê blocos e aguarda o limiar.
- **RECORDING** a partir de um comando manual ou do disparo.
- **COMPLETE** quando o alvo de frames ou Stop finaliza PCM válido.
- **ERROR** após falha de captura. A tomada fica indisponível e os contadores permanecem legíveis.

Uma tomada completa permanece até `rec discard`. O SampleStore publica
ID 1, geração incremental, taxa, canais, profundidade PCM, frames, duração
em microssegundos, nota fundamental MIDI, pico, RMS e validade. O ID/Geração
é conferido a cada leitura. A exportação copia blocos sob o mesmo owner e
a entrada seguinte só pode começar depois do descarte da tomada. A única
amostra publicada ao controle é um resumo de metadados. Uso compartilhado
com o DSP exigirá retenção e devolução explícita de handles, conforme o
[plano G1](G1_ENGINE_ARCHITECTURE_PLAN.md).

## Console

No monitor USB Serial/JTAG, enviar uma linha por vez e conferir o retorno.

| Comando | Efeito |
| --- | --- |
| `rec status` | Estado, codec, RX e TX, níveis do último bloco, frames, clipping, perdas e armazenamento |
| `rec init` | Repetir vínculo quando o worker estiver disponível e sem tomada |
| `rec length 1\|2\|5` | Fixar a duração limite, inicialmente 5 s |
| `rec start` | Começar gravação manual |
| `rec arm 600` | Armar captura com limiar 600 em unidades PCM16 |
| `rec stop` | Finalizar antecipadamente ou desarmar se ainda sem PCM |
| `rec cancel` | Cancelar captura sem publicar a tomada, ou limpar erro |
| `rec gain 18` | Ganho em dB, de 0 a 42 em passos de 6 |
| `rec root 60` | Nota fundamental da próxima tomada, MIDI 0–127 |
| `rec sd` | Tentar montar FAT e desmontar, sem criar arquivos |
| `rec save` | Exportar a tomada válida com nome exclusivo |
| `rec discard` | Liberar a tomada concluída ou limpar o erro |

Em `CAPTURE`, `error` vem do gravador e `command_error` do último
comando. Valores 0–9 correspondem, em ordem, a None, InvalidArgument,
InvalidState, Unavailable, NoMemory, Start, Stop, Read, Timeout e Overrun.
`input_rms`, `input_peak` e `input_clipped` referem-se ao último bloco
lido. `rms`, `peak` e `clipped` acumulam a tomada corrente.

O modo limiar exige dois blocos consecutivos de 256 frames acima do RMS
configurado após remover a média **da análise** e verifica a presença de
sinal em pelo menos um oitavo das amostras. A gravação começa no segundo
bloco. Para sons impulsivos curtos, iniciar manualmente antes do evento.
O PCM original preserva o nível e o offset da entrada. Sem pre-roll,
a primeira janela fica de fora.

PCM mono de 48 kHz usa 96.000 B/s. As opções de 10 e 30 s exigem
`CONFIG_SMKP4_CAPTURE_LONG_TAKES=y` e consomem 960.000 e 2.880.000 B,
respectivamente. O gravador usa apenas PSRAM e exige 4 MiB adicionais
livres antes de reservar uma tomada. O worker e as operações RX/SD
checam os limites internos pós-boot do AMY e uma margem de alocação.
A reserva é uma checagem de admissão, sujeita a alocações simultâneas.

## MicroSD e WAV

A auditoria encontrou NVS para presets e o uso do LDO3 no display,
sem montagem SD existente na aplicação standalone. O adaptador usa
SDMMC/FatFs do IDF, slot 0 de 4 bits e 20 MHz nominal, LDO4, cartão FAT
com diretórios longos habilitados. As operações fazem mount, sincronização,
unmount e liberação do LDO por solicitação. `ready` significa que a última
operação concluiu e o volume já foi desmontado. A flag de formatação
automática permanece desligada. Montagem ou exportação podem falhar sem
perder a tomada em PSRAM. O cartão ausente não participa do boot.

A primeira exportação cria `/P4my/samples`, `/P4my/recordings` e
`/P4my/presets`. Somente `recordings` recebe arquivos. O writer emite
RIFF/WAVE PCM16 mono little-endian a 48 kHz e calcula o tamanho pelos frames
capturados. Procura o primeiro `REC_0001.WAV` a `REC_9999.WAV` livre e
cria o `.TMP` correspondente com exclusividade. Depois de escrever, executa
`fsync`, verifica o fechamento e publica pelo rename sem sobrescrita do
FatFs. Interrupções podem deixar um temporário se o cartão se tornar
inacessível. Novas exportações pulam temporários preexistentes. Sucesso
só gera `CAPTURE_SAVED` após publicação e desmontagem bem-sucedidas.

A audição nesta etapa é do WAV exportado. A saída embutida usa a fila
`UnifiedOutput`, com geração musical para Panic e troca de patch.
Audição direta exigiria uma referência de tomada retida até o ACK do
consumidor e uma transição com rampas nos dois sentidos. Essa integração
fica para G1, após confirmar as margens de RX/TX e storage.

[Base elétrica](G01_CODEC_BINDING.md) · [Qualificação física](G01_HARDWARE_QUALIFICATION.md)
