# G1 — Plano de integração de engines

A implementação da G1 está descrita no [roteador de engines](G1_ENGINE_ROUTER.md)
e no [relatório de testes](G1_TEST_RESULTS.md). O plano abaixo preserva os
contratos propostos a partir da G0.1.

A G0.1 acrescenta um worker de captura e exportação com
[perfil opt-in](G01_CODEC_BINDING.md) e [SampleStore de uma tomada](G01_SAMPLE_CAPTURE_AND_STORAGE.md).
A unidade de trabalho do render continua sendo o bloco de 256 frames a
48 kHz. Os contratos abaixo descrevem a evolução após a
[qualificação de bancada](G01_HARDWARE_QUALIFICATION.md).

| Módulo | Contrato mínimo e ponto de integração |
| --- | --- |
| Engine Router | Proprietário `amy_owner`. Recebe eventos após a política musical e chama o motor selecionado no limite do bloco. Cada motor oferece note on/off por identidade da nota, aplicação de parâmetros por ID, render estéreo e reset. Troca com liberação pelo dono antigo, silêncio/fade e confirmação via snapshot. Iniciar com AMY ou um motor adicional por vez. |
| Audio Capture | Fonte independente, blocos PCM16 mono e taxa explícita. G0.1 publica uma tomada imutável para exportação síncrona no worker. Reutilizar o mesmo formato no sampler e confirmar margens com RX/SD antes de ligar a captura à saída. |
| SampleStore | Handle por ID e geração, PCM imutável enquanto em uso, canais, taxa, quantidade de frames, root MIDI, loop dentro dos limites. A G0.1 implementa geração e metadados PCM, com leitura no worker. Para audição, o worker deverá reter o buffer até confirmação de devolução por fila limitada. A saída retoma AMY com rampa após Stop, Panic ou fim da tomada. A liberação de heap permanece no worker. |
| PCM Sampler | Usa o mesmo contrato do router, com voz limitada, interpolação linear, leitura fora dos limites tratada, loop e ADSR. A contribuição é renderizada em bloco pré-alocado com formato e headroom definidos. Primeiro avaliar a API de PCM em memória do AMY como alternativa ao motor separado. |
| Granular | Mesmo contrato, sample retido, pool fixo de vozes/grãos, parâmetros com rampas, RNG com semente e descarte determinístico. Comparar prazo máximo e polifonia sob carga antes de ampliar o pool. |
| Mixer estéreo | Combina blocos em acumulador com headroom suficiente, rampas de ganho e saturação na única fronteira PCM16. No primeiro incremento, o caminho AMY toca sozinho através do comportamento atual, com comparação de PCM como teste de regressão. |
| FX compartilhados | Manter o DSP e os presets AMY no começo. `amy_fill_buffer()` processa por bus e entrega saída PCM já com FX, mix e limitador. O mixer posterior não tem acesso ao sinal seco. Encaminhar engines novos por um ponto seco validado ou extrair/adaptar só após comparação de PCM, caudas, memória e carga. |
| Perfis MIDI | Resolver dispositivo, cabo, canal, status, CC/nota e banco em `UsbInput` e no roteamento de controles, antes da mailbox musical. Perfil selecionado pela geração de engine, com snapshot do alvo e pickup por parâmetro. Preset sonoro e perfil são domínios distintos. |
| Resampling | Pré-FX precisa de um tap interno no bloco seco antes das primeiras operações de FX do AMY. Pós-FX vê o bloco PCM antes da fila de saída. Para ambos, usar um tap opt-in de cópia limitada para armazenamento pré-reservado e parar com contador se cheio. Sem retorno automático da gravação ao mixer. |

## Contrato musical

O tempo global, Harmony/Chord Assist, Quantizer, Arpeggiator e o sequenciador
continuam antes da seleção de engine. O destino recebe as notas efetivamente
emitidas, inclusive liberações e Panic, com a mesma identidade usada para
rastrear notas físicas, toques, arp e outros produtores. Trocas usam a
geração do motor e descartam mensagens pendentes de controles da geração
anterior. Notas antigas são liberadas no motor que as recebeu. Sustain e
latches seguem política de ownership, sem transpor uma nota novamente no
novo DSP. O BPM global continua sendo a referência de divisões, inclusive
para os FX sincronizados. Preserve configurações e a ordem de aplicação
dos domínios Performance Lock/Scenes. Só exponha parâmetros compatíveis
em cada engine e mantenha a semântica da predefinição anterior do AMY.

## Auditoria do SMK25

No firmware atual, o perfil Legacy S3 identifica USB VID:PID 4353:4B4D e
cabo 0. CH1 carrega os knobs e CH10, os pads com Note On/Off e a velocidade
recebida. KNOB-B e PAD-B operam localmente e os dois bancos são inferidos
independentemente pelas mensagens. O mapeamento de referência é
[Legacy S3](../smk-p4/docs/smk25_0142_legacy_profile.md) e
[bancos físicos](../smk-p4/docs/smk25_0142_physical_banks.md).

| Controle | A | B |
| --- | --- | --- |
| K1 | CC21 Character | CC29 Chorus Depth |
| K2 | CC22 Brightness | CC30 Delay Time |
| K3 | CC23 Motion | CC31 Delay Feedback |
| K4 | CC24 Shape | CC32 Delay Mix |
| K5 | CC25 Attack | CC33 Reverb Size |
| K6 | CC26 Release | CC34 Reverb Mix |
| K7 | CC27 Space | CC35 Master Tone |
| K8 | CC28 Edge | CC36 EQ Low |
| P1 a P8 | CH10 notas 36–43 | CH10 notas 44–51 |

O caminho vigente interpreta CC 0–127 como absoluto com pickup. O protocolo
relativo, outras revisões e perfis configurados no editor do controlador
exigem nova captura MIDI_TRACE em ambos os sentidos de giro, repetindo
perto dos extremos. CC1, CC64, pitch bend e CH1 CC114/115/117 já têm semântica
musical ou de transporte. Pads já atendem à rota configurada de performance
e gravação de passos. Só o perfil granular ativo deve resolver os conflitos:
conservar o tratamento de Note Off, evitar duplo consumo de um pad e liberar
latches ao trocar de perfil.

| Knob | GRAIN | SAMPLE | MOD/FX |
| --- | --- | --- | --- |
| K1 | Position | Sample Start | Attack |
| K2 | Size | Sample End | Release |
| K3 | Density | Loop Start | Cutoff |
| K4 | Spray | Loop End | Resonance |
| K5 | Pitch Spread | Root Note | LFO Rate |
| K6 | Scan Speed | Reverse | LFO Depth |
| K7 | Stereo Spread | Bit Depth | Delay Mix |
| K8 | Texture | Sample Rate | Reverb Mix |

Os três bancos lógicos são independentes do banco físico. A hipótese a
validar é P1–P3 seleção de página, P4 Record/Stop, P5 Freeze, P6 Reverse,
P7 Resample e P8 Hold/Release. Um banco físico distinto poderá selecionar
samples. Em G1, testar contrato e regressão AMY/Lock antes de associar os
controles. G5 qualifica interação, pickup e conflitos no SMK25.
