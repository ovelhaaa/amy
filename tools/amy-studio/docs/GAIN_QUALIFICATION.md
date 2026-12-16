# Qualificação de ganho E2.4

O contador histórico do P4my vê o PCM entregue pelo AMY antes do ganho master. O AMY escala o mix de bus, aplica a curva de soft clipping a partir de 29.491 LSB e fixa a magnitude em 32.767 a partir de 34.405 LSB na entrada da curva. O contador legado do P4 conta +32.767 e −32.768. A curva pode atingir +32.767 antes do limite rígido e o lado negativo dessa curva termina em −32.767. Portanto, amostras contadas no P4 identificam o teto do PCM do AMY. O contador, sozinho, não mede todo o tempo gasto na curva nem distingue o trecho tabulado do limite rígido.

## Reprodução

```sh
cmake -S labs/p4my-runtime -B build/gain -DCMAKE_BUILD_TYPE=Release -DP4MY_GAIN_DIAGNOSTICS=ON
cmake --build build/gain --target p4my_offline
python labs/p4my-runtime/gain_qualify.py build/gain/p4my_offline build/gain-results.json --catalog
```

No Windows, use `-G Ninja` e acrescente `.exe` ao runner. A configuração diagnóstica é Native. Ela observa filtros antes e depois, buffers de voz que entram no mixer, soma, pós-FX, entrada da conversão PCM16, PCM de AMY e PCM pós-master. As medidas mono de voz/filtro agregam todos os buffers observados. As medidas de bus são estéreo. Pico e RMS usam magnitude normalizada, mas o ganho interno do bus antecede a escala para PCM. O JSON inclui dBFS, crest factor, percentuais, eventos e maior sequência contígua de hard clipping para cada canal na conversão. Os probes ficam fora do binário padrão.

A matriz tem 308 combinações factory de 11 patches por sete velocities por quatro polifonias. Soma 70 condições de oito vozes nos patches da E2.3 com bypass, delay desligado, ativo, feedback elevado e expressão com sustain, retrigger, voice stealing e edição. Compara também duas sequências mistas determinísticas e os 229 patches admitidos com um acorde de oito notas a velocity 127, num total de 609 casos. A sequência offline aproxima a carga do navegador com tempos fixos em blocos. Ela não equivale à ordem de chegada de ACKs e temporizadores WebAudio.

## Resultados

- A matriz offline observou zero amostras no teto PCM e zero hard clips. Três patches da varredura entraram na curva tabulada, #166, #129 e #35. O maior pico pré-PCM16 foi 0,98523 FS no patch #166. O maior pico do PCM pós-master foi 0,24399 FS. Nos dois mistos determinísticos, os picos pré-PCM16 foram 0,28839 FS a velocity 48 e 0,57678 FS a velocity 96.
- O Chromium reproduziu o problema histórico a velocity 96 com o WASM original identificado no relatório E2.3 pelo SHA-256 `48ab9de4c7d45c3e32a6d0550e496486604061b69b1ea4392cc158e0518e6b39`. Em 65,19 s e 163 ciclos, o P4 contou 2.092 amostras no teto antes do master, com zero underruns, frames ausentes, overruns e OOM. A E2.3 havia contado 12.956 em seu ensaio de 305 s.
- A E2.4 repetiu a carga mista de velocity 96 por 65,38 s. Foram 1.762 amostras no teto, todas em leituras com o patch Juno #0, e um underrun com 3.072 frames ausentes. A repetição de 33 s exportou os eventos aceitos por bloco. O Native reproduziu exatamente as 1.076 amostras no teto registradas pelo Chromium naquele ensaio. A captura está em [gain-juno96.events](../../../labs/p4my-runtime/test/gain-juno96.events).
- No replay, o pico antes do filtro foi 0,63850 e depois foi 22,31027 em unidades internas. Após soma das vozes e efeitos, o ganho do AMY levou a entrada da conversão a 1,63048 FS. Cada canal registrou 259 amostras na curva tabulada e 797 acima do limite rígido, com até 68 amostras consecutivas (1,42 ms). O PCM pós-master ficou abaixo de 0,25 FS. Os taps do AMY incluem blocos internos de preparação do patch, além dos blocos lidos pela saída P4my.

### Isolamento da causa

Reexecute a captura e as ablações sobre a ordem de comandos aplicada pelo Worker.

```sh
python labs/p4my-runtime/gain_qualify.py build/gain/p4my_offline build/gain-replay.json --replay labs/p4my-runtime/test/gain-juno96.events
```

Para capturar outro ensaio, rode `python labs/p4my-runtime/browser_test.py build/live-site --soak 33 --soak-only --velocity 96 --gain-trace build/capture.events --report build/capture.json`. O gate de estabilidade continua falhando se houver clipping. A captura e o relatório são gravados antes dessa avaliação.

| Replay | Pico pós-filtro interno | Pico pré-PCM16 | Hard clips por canal | Teto PCM contado pelo P4 |
| --- | ---: | ---: | ---: | ---: |
| Capturado | 22,31027 | 1,63048 FS | 797 | 1.076 |
| Delay desligado | 22,31027 | 1,64690 FS | 802 | 1.082 |
| Cutoff de fábrica | 8,42392 | 0,57232 FS | 0 | 0 |
| Sem pitch bend | 24,57200 | 1,80609 FS | 1.194 | 1.420 |
| Sem sustain | 22,31027 | 1,63382 FS | 801 | 1.086 |

A condição que reproduz o problema é editar cutoff durante a sequência sustentada do Juno #0. O aumento aparece no filtro, antes do mixer e do delay. O teto ocorre na conversão PCM16 do AMY. Pitch bend, sustain e delay alteram a contagem, mas cada remoção isolada preserva a saturação. Nesta captura, manter o cutoff de fábrica elimina o problema. A instrumentação observa a saída do filtro e não distingue os mecanismos internos de seus coeficientes e estados.

O DSP, o ganho, as velocities de estresse e a ROM seguem as referências existentes. A E2.5 pode comparar transições de cutoff com a captura acima, incluindo a exatidão Native/WASM, a dinâmica do ataque e a resposta em notas sustentadas.
