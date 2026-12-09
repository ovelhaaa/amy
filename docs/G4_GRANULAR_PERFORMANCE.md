# G4 · Performance granular

**Play** abre ou libera um emitter de audição na nota fundamental configurada. **Stop** silencia o engine via sinal fora da fila. **Panic** passa pelo mailbox musical global e invalida as gerações antes de aplicar comandos pendentes. O pool permanece em 16 com quatro emitters, Allocation Reserve, interpolação linear inicial e caminho seco.

**Hold** retém notas diretas USB soltas. CC64 continua por canal. Desligar Hold libera somente as notas soltas sem pedal, e soltar o pedal preserva as notas enquanto Hold estiver ativo. Stop, Panic, desconexão, troca de engine ou aquisição de nova fonte encerram Hold. O sustento do Arp, sequencer e Harmonic Pads acionados na interface segue o contrato de cada recurso.

**Freeze** mantém a emissão e suspende Scan. Position continua editável. O descongelamento retoma o movimento do centro atual. Grãos já disparados retêm a região usada no disparo. A edição dos limites de região redefine o offset de Scan conforme o contrato do engine existente.

**Reverse** alterna entre 100% de probabilidade e o valor anterior. K6 da página SAMPLE controla a probabilidade diretamente, incluindo valores intermediários. Ambos os caminhos alteram o mesmo parâmetro. A direção de um grão em curso permanece ligada ao disparo e ao modo de borda.
