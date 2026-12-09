# G4 · Plano de performance granular

A abertura de G4 depende da qualificação física do perfil G3.1 de 16 grãos. Use os cenários de pressão, ataque e Freeze do [relatório G3.1](G31_TEST_RESULTS.md) para repetir a carga em bancada. Feche margem de áudio e RAM, comportamento de USB/SD sob pressão, integridade de ownership em mudanças rápidas e audição dos presets antes de aumentar a carga. A escolha de maior pool ou interpolação depende dessa bancada.

1. Projetar a tela GRAIN em torno de região, scan, Freeze e poucos parâmetros de ajuste imediato. Derivar os marcadores de snapshots limitados do Audio Owner.
2. Testar páginas GRAIN/SAMPLE/MOD-FX com os oito CCs observados no SMK25, indicação de página e pickup pelo valor confirmado. Use o [perfil experimental do laboratório](G31_WEB_MIDI.md) para validar os dois bancos antes de fixar os destinos do firmware. Definir as seleções de pad após observar eventos físicos.
3. Expor presets e configurações versionados e decidir como manter referências de PCM ao salvar ou perder acesso ao SD.
4. Avaliar entrada opcional de intervalos do Harmony existente para a dispersão. Os emissores continuam recebendo as notas decididas pelo Runtime.
5. Prototipar CLOUD ou PULSE usando o mesmo núcleo somente após definir as regras de disparo e ownership. A etapa seguinte pode estudar FX compartilhado depois de medir conversões de nível, headroom e orçamento de caudas.
