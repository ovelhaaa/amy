# G4 · MIDI contextual

O P4my usa a estratégia A. Cada banco físico fornece oito posições da página MIDI selecionada. Mudar a página View na touchscreen preserva a página MIDI. O seletor MIDI e os pads de controle fazem a seleção explícita.

Pickup usa as posições de origem do controle em 0–127. Size, Attack e Release têm curvas logarítmicas. Density é quadrática para dar resolução na parte baixa. Scan usa 64 como zero e uma curva quadrática em ambos os sentidos. Destinos discretos usam uma banda de histerese de dois passos junto à fronteira. O pickup para escolhas discretas usa o centro da faixa efetiva.

A aquisição usa o controle Pickup compartilhado com AMY e PCM. Ao ultrapassar o alvo, a primeira amostra confirma o valor existente. Os movimentos seguintes alteram o parâmetro. Trocar de página ou banco físico, editar pelo toque, substituir fonte, mudar de engine, reconectar ou detectar overflow reinicia a aquisição relevante. O monitor MIDI existente mostra posição confirmada, posição física e sentido de aquisição. O encaminhamento tem validação de dispositivo e geração USB. As seleções de página, mais as edições recebidas depois em uma mesma fila USB, são processadas em ordem.

Firmware filtra o perfil granular em GRAIN. Mensagens de nota, sustain, modulação e bend seguem a política musical existente. A porta USB fixa o destino de um pad entre Note On e Note Off, inclusive ao mudar de perfil. Uma tecla de comando consumida gera só o evento de controle.
