# G3.1 · JSON e gravação

O `p4my-grain-preset` v2 inclui parâmetros por ID, nome do preset, referência de fonte, raiz, região em milésimos da seleção, seed, pool, emitters e BPM de referência. A importação v1 preserva quota fixa, offset e Freeze G3, energia medida por padrão e pitch latched. O PCM é fornecido separadamente.

O `p4my-grain-evaluation` v1 inclui build do DSP, commit, SHA-256 de fontes do build e do WASM, navegador, taxa, quantum, referência PCM e seu SHA-256, opção de alocação, configuração, métricas e erros recentes. A telemetria inclui energia, guard, clipes, latências, ocupação e distribuição por emitter confirmado. A latência de áudio do navegador e o tempo de render do worklet não são estimados pelo relógio da interface.

Capturar sessão grava até 8.192 eventos e conta os excedentes. A captura inclui configuração e telemetria iniciais, parâmetros, mensagens MIDI, comandos enviados e timestamps relativos monotônicos na thread da interface. Identificadores de source são números temporários. Nomes de dispositivos são omitidos. Encerrar captura congela o relatório até o próximo início. Os timestamps descrevem o envio, com precisão de reprodução diferente do agendamento por frame das fixtures. Sessões que começam com áudio em andamento exportam o snapshot inicial, mas não reconstituem a fase interna do RNG ou de vozes já abertas.

O AudioWorklet grava sua saída estéreo por até 60 s, com taxa real e tamanho delimitado. O ZIP contém o WAV, preset e sessão associados ao mesmo nome, incluindo taxa e frames reais da gravação. O JSON contém metadados e hash da fonte sem anexar o PCM de entrada. O WAV contém a saída solicitada. O navegador bloqueia troca de fonte ou reset do engine durante gravação e captura.
