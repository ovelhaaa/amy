# G1 — Ownership de samples

O worker de captura e storage continua dono dos buffers. Há três slots
para publicação, retenção e aposentadoria. O worker escreve um descritor
imutável e publica seu índice por uma troca atômica. O Audio Owner retém
um slot por vez e devolve o anterior ao receber outro. O worker pode
substituir uma publicação pendente que ainda não chegou ao Audio Owner.
Apenas o worker recolhe slots devolvidos e libera PSRAM. O snapshot
público leva metadados, com o ponteiro PCM zerado.

ID e geração identificam a publicação. O empréstimo ativo é estável
até a devolução pelo Audio Owner. Nenhum consumidor externo recebe um
endereço para aquisição livre. Há uma tomada G0.1, um sample residente
selecionado e buffers transitórios para publicação/importação. Cada
importação aceita até 2.880.000 bytes de PCM após checar 4 MiB de
reserva na PSRAM. Erro de alocação, parsing, montagem ou fechamento
preserva a publicação anterior.

A última gravação é emprestada diretamente do buffer da G0.1. Exportar
essa tomada é permitido porque o PCM é imutável. O descarte enquanto
emprestado retorna InvalidState. Depois de `sample unload` ou de
substituir o sample, aguarde a confirmação do Audio Owner e descarte
novamente. A transição conserva os últimos valores escalares da voz
para uma rampa curta, então dispensa conservar o buffer devolvido.

O catálogo pesquisa `/P4my/samples` e `/P4my/recordings` com até
256 entradas visitadas por diretório, 16 arquivos e 63 bytes por nome.
O excesso de 256 entradas é explícito. No catálogo admitido, os arquivos
são ordenados por diretório e nome, conservando os 16 primeiros e
informando truncamento. A seleção leva índice e revisão do catálogo.
Nomes vêm da enumeração, com extensão WAV e separadores rejeitados.
Leitura e enumeração reutilizam a montagem FAT/SDMMC da G0.1, sem
alterar os arquivos e sem habilitar formatação automática.

As colunas de metadados incluem nome, origem, taxa, canais, frames, root,
pico/RMS quando disponíveis e limites de reprodução/loop. Loop fica
indefinido para as fontes iniciais. O contrato é PCM linear assinado de
16 bits. A taxa válida de importação vai de 8 a 96 kHz.
