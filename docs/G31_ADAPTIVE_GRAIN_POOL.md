# G3.1 · Pool adaptativo

O perfil GRAIN usa quatro emitters e 16 grãos. O pool físico continua fixo. A admissão escolhe entre quota G3, divisão entre emitters elegíveis e divisão com reserva. Uma tecla pressionada ou sustentada é elegível. Release deixa de receber disparos imediatamente e os grãos associados concluem a janela ou o envelope. O limite por emitter adaptativo é o teto de capacidade dividida pelo número de elegíveis. Um emitter acima do novo teto espera enquanto os grãos terminam.

A reserva configurada deixa um slot compartilhado para cada emitter que ainda pode iniciar ou que aguarda o primeiro grão. O primeiro grão pode ocupar a reserva. Com um emitter ativo no perfil de quatro, cabem 13 de 16 grãos. Em um perfil de um emitter, cabem os 16. A admissão gira entre os emitters. Ao recuperar uma vaga, uma nota que ainda não emitiu faz uma tentativa antecipada e reinicia sua cadência. O motor não recupera grãos individuais. O mecanismo G3 de reaproveitar um emitter em release continua com rampa de 3 ms.

O cenário pareado de entrada progressiva com Size 500 ms registrou 270 ms de espera máxima sem reserva e primeiro grão no frame inicial com reserva. A contribuição isolada acima de −60 dBFS apareceu em até 15,46 ms com reserva, incluindo o ataque. Esse resultado depende dos eventos, duração, fonte e envelope. Troca de política em meio à execução ou grãos em release podem consumir vagas até que terminem.

Veja [scheduler](G31_SCHEDULER_REFINEMENT.md) e [resultados](G31_TEST_RESULTS.md).
