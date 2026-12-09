# G3.1 · Laboratório WASM

Use os comandos do [G3](G3_WASM_LAB.md), substituindo a pasta de saída por `build/g31`. Use `--fixtures` em `build_web.py` para disponibilizar os pares. O laboratório estático mantém dependências externas fora do render. O worklet valida uploads, offsets, tamanho e ordem dos chunks e só publica um banco PCM completo. Os snapshots são solicitados a 10 Hz.

Performance concentra Position, Size, Density, Spray, Pitch Spread, Scan, Stereo Spread e Texture. Avançado reúne envelope, scheduler, energia, alocação, pitch, regiões e interpolação. Diagnósticos mostra ocupação por nota, taxas, contribuição, nível, guard e captura de sessão. As seções usam o visual cinza-escuro/laranja já estabelecido.

A/B usa renders sequenciais pareados. Cada grupo usa a mesma fonte, eventos, taxa, bloco, capacidade, emitters e seed. Igualar RMS atenua em reprodução cada variante até o menor RMS estéreo integral do grupo. Os WAVs e fontes ficam intactos. Compare G3 legado com G3.1, políticas, energia, janelas, pitch, borda e interpolação. A gravação captura a saída do worklet. A reprodução A/B segue um caminho separado de monitoramento e fica desabilitada durante uma gravação.
