# G3 · Equivalência Native e WASM

```sh
node labs/granular/equivalence.mjs build/g3/native/grain_native build/g3/web/grain.wasm build/g3/equivalence.json
```

O teste prepara PCM16 sintético determinístico e executa os mesmos eventos nos dois binários. São 16 cenários de oito segundos a 44,1 ou 48 kHz com capacidades 8/16/32/64, 1/4/8 emitters, mono e estéreo, três janelas, três schedulers, linear/Hermite, sustain, bend, Freeze, troca de região e Panic. Cada cenário tem seis checkpoints com contadores, fase de scan, estado de cada grão, identidade de emitter, estágio de envelope e nível. O render compara todos os frames. Os builds usam `-ffp-contract=off` e preservam as regras ordinárias de ponto flutuante.

Contadores e decisões discretas devem coincidir exatamente. O contrato de teste tolera erro ≤ 1 frame em posições/extensão de origem para acomodar implementações de exponencial e trigonometria. A amplitude tem limites independentes para erro máximo (0,01 FS), RMS (0,00035 FS) e viés DC (0,00002 FS). O manifesto informa os valores encontrados e a fração bit a bit, além dos tempos Native e WASM. O relatório Node mede o WASM isolado, com o relógio do host. A renderização do navegador é testada à parte.
