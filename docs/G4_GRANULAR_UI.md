# G4 · Interface GRAIN

Abra SAMPLE, escolha uma fonte e selecione GRAIN. Os seletores AMY, PCM e GRAIN usam o Engine Router. Uma fonte válida habilita PCM e GRAIN. A transição conserva o fade de 128 frames. O painel fecha em **Fechar** e devolve acesso às telas, aos pads de toque e ao Performance Lock do AMY.

A linha Source mantém o navegador do PCM. **Listar SD** consulta o catálogo, **Carregar** usa a revisão da lista, **Gravacao** usa a tomada válida residente e **Fixture** carrega uma demonstração. O worker mantém a fonte anterior durante a tentativa de carga. O catálogo atual admite 16 entradas em `/p4my/samples` e `/p4my/recordings`, conforme as regras do [sampler](G2_SAMPLE_EDITOR.md). Paginação, troca manual de diretório e cancelamento de I/O ficam pendentes.

A toolbar exibe Hold, Freeze, Play, Stop e Panic no modo GRAIN. **Reverse** fica junto aos seletores de página. **View** seleciona os sliders. **MIDI** seleciona a página física do controlador. **GRAINS** abre o diagnóstico. A página SHAPE concentra os controles avançados disponíveis. O painel usa o tema escuro com destaque laranja sobre a interface P4my existente.

No perfil com captura, **Recording** exibe o estado confirmado do codec e a seleção de duração, REC, STOP REC, tomada residente, exportação WAV e descarte com confirmação. A captura roda no worker. Descarte fica indisponível quando a tomada é a fonte atual. O worker valida também retenções pendentes e chamadas concorrentes.

O header geral continua na interface de origem. O painel informa engine, transição e fonte. BPM, Harmony, quantização e indicadores globais são acessados nas telas atuais. O header dedicado com preset e Lock granular fica pendente.
