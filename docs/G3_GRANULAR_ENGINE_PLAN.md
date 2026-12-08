# G3 · Plano do Granular Engine

Começar com um núcleo portátil que retém a mesma visão PCM imutável e recebe eventos do Audio Owner. Usar o leitor fracionário, regiões, interpolação e rampas de `pcm_dsp.h`; aproveitar o padrão do pool fixo e da soma estéreo. O sinal de scan deve ser separado do pitch de cada grão. Pan pode ser computado no disparo.

1. Implementar grãos independentes e um pool fixo. Iniciar pelo modo GRAIN cromático em Native e WASM, com capacidade conservadora e fixtures sintéticas.
2. Adicionar janelas triangular, trapezoidal e Hann com tabelas fixas ou coeficientes preparados fora do render. Medir amplitude de sobreposição e clique no início/fim.
3. Introduzir randomização determinística por grão para posição, pitch e pan. Testar saturação do pool, extremos de densidade e regiões de um frame.
4. Implementar scan e freeze como controle de posição, mantendo a gestão de leitura por grão. Restringir a busca aos frames válidos.
5. Medir prazo, stack e PSRAM na Guition antes de ampliar densidade e expor outras páginas ou modos.

O worker continua dono dos buffers. O modo GRAIN deve encerrar leituras antigas antes da troca de sample. Para viabilizar FX, use as medições da G2 e mantenha o caminho seco como referência. Streaming e expansão de engines permanecem fora deste incremento.
