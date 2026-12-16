# E2.3 — Latência e confiabilidade MIDI do P4my Live Lab

**Safe passou em 305,21 s de áudio sob contenção controlada e permanece como padrão.** Os três perfis menores reduziram o tempo de Note On, mas tiveram underruns na carga mista e ficam experimentais.

A E2.3 parte da correção E2.2-Fix. O PR #66 já constava da `main` em `e171e0dc` quando o trabalho começou. A correção foi aberta como [PR #68](https://github.com/ovelhaaa/amy/pull/68). A E2.3 está no [PR #69](https://github.com/ovelhaaa/amy/pull/69), empilhado sobre a branch da correção. O laboratório segue o perfil P4 `guition-editor-8` com 229 patches admitidos, oito vozes, 64 osciladores, estéreo a 48 kHz e blocos DSP de 256 frames. Essa geometria vem do firmware P4. A recomendação histórica de 128 frames para o SMK-S3 se refere a outro alvo.

## Proteção MIDI e gerações

O teste de regressão falhou na E2.2 com `true !== false` quando um All Notes Off de outro canal entrou numa fila cheia de Note Off. O teste cobre também expulsão potencial de Sustain Off por Note Off, Note On com velocity zero, CC120 e CC123, saturação distribuída nos 16 canais e Panic com a fila cheia.

Note On e Sustain On podem ceder lugar a uma liberação. Bend, modulação e edição são os primeiros candidatos ao descarte. Nenhuma liberação já enfileirada pode ser expulsa. Se a admissão de uma liberação falhar, o Engine registra um descarte e um Panic de segurança, fecha a admissão, invalida a geração, limpa a fila e o ownership de notas e sustain, silencia a saída e aguarda o runtime e a nova geração de PCM. A fila termina a tentativa de inserção antes de o Engine acionar a recuperação. O comando que a provocou fica na geração invalidada.

O lote em trânsito devolve crédito por sequência e geração; ACKs antigos ficam fora do estado aplicado. Panic tem uma posição própria entre as barreiras pendentes e precede o último patch solicitado. O Worker executa a correção global no runtime real. Os testes Chromium exercitam acorde de oito vozes sob saturação, sustain ativo na desconexão MIDI, suspensão com entrada, ACK obsoleto, Panic durante materialização, retomada e nota nova após a recuperação. O teste usa injeção Web MIDI e lê notas/sustain do WASM.

## Sessão de áudio

| Perfil | Créditos e priming | Capacidade | Capacidade a 48 kHz |
| --- | ---: | ---: | ---: |
| Performance | 2 | 512 frames | 10,67 ms |
| Balanced | 4 | 1024 frames | 21,33 ms |
| Relaxed | 6 | 1536 frames | 32,00 ms |
| Safe | 8 | 2048 frames | 42,67 ms |

O perfil validado acompanha a inicialização do Worker e do AudioWorklet. O Worker cria exatamente o número negociado de buffers transferíveis de 1 KiB; cada slot é devolvido quando consumido ou invalidado. A capacidade inclui créditos no Worker, em trânsito e no FIFO. O limiar de priming é explícito e usa todos os créditos na primeira versão. O Worklet mede a ocupação após o consumo de cada quantum ativo. O máximo inclui a ocupação na recepção. Após um underrun o Worklet preenche o trecho ausente com zeros, conta frames ausentes e volta a fazer priming. Um reset de geração invalida somente o PCM anterior. O perfil só muda depois de Stop, e Safe continua como padrão. O painel mantém a escolha local validada, oferece retorno ao Safe, sinaliza underruns recorrentes e exporta a última amostra da sessão como JSON.

## Relógios e observação

- A janela normaliza o `Event.timeStamp` de teclado e MIDI e o relógio de enqueue para `performance.timeOrigin + performance.now()`. A mesma referência monotônica no Worker permite medir despacho até enqueue, permanência na fila, despacho até envio, envio até recepção, despacho até aplicação e aplicação até a conclusão do primeiro bloco subsequente. O primeiro bloco pode aguardar crédito de PCM. São agregados de comandos individuais; amostras negativas por quantização de relógio ficam fora dos agregados.
- O Worklet usa o relógio de frames de áudio. O frontend correlaciona amostras de entrega com uma leitura de `AudioContext.currentTime` entre duas leituras monotônicas. A estimativa tem incerteza de pelo menos um quantum, 2,667 ms no Chromium observado, além de variação de agendamento. Valores ligeiramente negativos são limitados a zero e correlações mais antigas são descartadas. O jitter é o desvio absoluto entre o intervalo de duas entregas no Worklet e um bloco de 256 frames, excluindo o burst inicial de priming. Entregas agrupadas podem produzir jitter mesmo com reprodução contínua.
- O backend informa `baseLatency` e, quando disponível, `outputLatency`. O painel calcula buffering observado a partir de frames no FIFO. Esses componentes são estimativas distintas; o teste digital observa o sinal pós-ganho no navegador. A medição física exige MIDI e áudio capturados juntos.
- A amostragem de transporte é de um pacote a cada 32 e o Worklet publica a 5 Hz. Contadores e mensagens do callback são reutilizados. O tempo de render do Worker inclui DSP e a cópia PCM, mas exclui o envio da mensagem. O histograma usa bins de 0,05 ms até 10 ms, com o último bin representado pelo máximo observado. O custo isolado do callback, do compositor e do backend do sistema permanece sem medição.

## Resposta digital e transições

A prova usa o patch FM #128, nota 69 com velocity 96, instância determinística e echo em zero. Os demais efeitos seguem o padrão do runtime. O harness lê o canal esquerdo após o ganho da sessão. Usa RMS em duas janelas consecutivas de 48 frames, com limiar de 32 LSB e passo de 12 frames. Para bend de dois semitons, compara autocorrelação nos períodos de 109 e 97 frames com confirmação em duas janelas; a leitura corresponde ao fim da janela de confirmação. A referência offline mede o envelope no mesmo WASM sem buffering WebAudio. A aplicação no runtime é quantizada a 256 frames. A marca de emissão usa `AudioContext.currentTime`, quantizado pelo navegador. As distribuições incluem os custos de detecção e, conforme o evento, o envelope. O harness registra 35 eventos de cada tipo por perfil, incluindo Note On, Note Off, retrigger, acorde, liberação do sustain e bend.

Uma troca preserva a máscara de performance do firmware e invalida o PCM antigo. Em vez de cortar a amostra de saída diretamente, o Worklet decai a última amostra de cada canal por 96 frames e aplica fade-in de 96 frames ao novo PCM. Panic segue com mute imediato e recuperação do ganho na confirmação. Há um único runtime. A confirmação exige aplicação pelo Worker e o primeiro consumo do PCM novo. Trocas rápidas mantêm somente a última seleção em espera, com prioridade independente para Panic. O harness registra solicitação a ACK, solicitação a pronto, tempo no Worker, frames descartados, reset a saída, salto máximo de amostra e energia residual. A sondagem das caudas espera deliberadamente 65 ms antes de enviar a nota seguinte; a duração capturada inclui esse intervalo e pode incluir sinal de FX preservado conforme o firmware.

## Resultados

O [JSON consolidado](STUDIO_E2_3_RESULTS.json) reúne resultados, perfis, build, ROM e histogramas por evento.

Windows x64, Ryzen 7 7730U de 16 CPUs lógicas, Chromium headless 159.0.8154.6, Node 24.11.1 e Emscripten 4.0.22. O backend reportou 48 kHz, quanta de 128 frames, 10,67 ms de base e 48 ms de saída. A ROM observada foi `3e76efb6519174663fb81073fa4e8332130489b991b4d3c6825535e1e8516a5e`. A carga controlada executa um burst ocupado de 4 ms em Worker separado, seguido por um timer de 8 ms. A primeira matriz coincidiu com builds locais, incluindo o firmware P4. Essa contenção adicional fica registrada como condição de estresse. Os ensaios posteriores usam sessões em sequência.

### Resposta musical digital

| Perfil | Amostras | Média | Mediana | P95 | P99 | Mín. | Máx. | Desvio padrão | Média Note On |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Performance | 210 | 16,51 | 15,00 | 28,00 | 28,00 | 10,00 | 28,50 | 6,71 | 10,58 |
| Balanced | 210 | 27,00 | 21,25 | 38,75 | 38,75 | 10,75 | 38,75 | 6,81 | 21,09 |
| Relaxed | 210 | 37,28 | 31,88 | 49,50 | 50,25 | 26,00 | 55,50 | 7,23 | 31,00 |
| Safe | 210 | 48,31 | 45,25 | 60,00 | 60,75 | 26,50 | 67,00 | 7,08 | 41,97 |

Valores em ms, calculados a partir dos frames. Cada JSON registra um histograma com bins de 1 ms para o total e para cada evento. A calibração offline encontrou ataque no primeiro intervalo observável, soltura após 636 frames (13,25 ms) e 465 frames (9,69 ms) para o detector de bend. Os valores de Note On foram próximos à ocupação de créditos esperada; os maiores valores da distribuição incluem o envelope e a confirmação do detector. Todas as 840 respostas foram identificadas. Na matriz de estresse houve, respectivamente, 0, 1, 4 e 2 underruns nos quatro perfis (0, 1.024, 3.584 e 3.072 frames ausentes). O gate atual de qualificação de resposta exige zero falhas de transporte, mesmo quando todas as respostas foram identificadas.

O reteste isolado do Safe, com o Worker de contenção e sem o build de firmware concorrente, aprovou 210 respostas com zero underruns, frames ausentes e overruns. A média de Note On foi 42,42 ms e o P99 42,50 ms.

Nas trocas observadas durante esse teste, o pior ACK foi de 10,8 ms e o pior tempo até pronto de 21,3 ms, ambos em Relaxed. Do reset à primeira saída foram observados 0 a 10,67 ms com limiar de priming cheio. Foram descartados até 2.048 frames antigos no Safe. A rampa dura 2 ms. Na análise com espera deliberada antes da próxima nota, houve trechos contínuos devido a caudas e intervalos silenciosos detectáveis de até 5.048 frames (105,17 ms), incluindo a espera de entrada registrada no JSON. O maior salto na janela ao redor do reset foi 0,00145 da escala digital. As caudas medidas antes da nota seguinte chegaram a 0,01111 da escala digital. Parte das trocas ficou sem intervalo silencioso identificável com o limiar escolhido. Os testes medem a saída digital e deixam a avaliação auditiva para o procedimento manual.

### Carga mista e qualificação

A primeira carga com velocity 96 no Safe completou 305,14 s de áudio, 774 ciclos com sinal estéreo, zero underruns, frames ausentes, overruns e OOM. A execução falhou no gate por 12.956 amostras saturadas no engine antes do ganho master. O teste de 15 s com Performance a 96 também registrou clipping. A 72, Balanced e Relaxed tiveram clipping e underruns sob contenção adicional. A carga calibrada usa velocity menor, mantém acordes, algoritmo, edições, efeitos e rajadas, e conserva o mesmo gate de zero clipping. As tentativas de estresse continuam nos resultados.

**Safe — PASS.** A revisão `666c6e3d`, com velocity 48 e contenção controlada, completou 305,21 s no relógio de áudio e 764 ciclos de oito notas com sinal estéreo. Foram observados 14.893.056 frames renderizados e 14.631.168 consumidos nos últimos snapshots dos respectivos contadores. A diferença inclui PCM descartado nas barreiras e janelas de publicação distintas. Underruns, frames ausentes, overruns, clipping e OOM ficaram em zero. Houve 4.176 descartes intencionais nas rajadas, sem necessidade de Panic por saturação nesse ensaio. O mínimo após um quantum chegou a zero sem quantum incompleto; a média foi 1.727 frames (35,98 ms) e o máximo 2.048 frames. O jitter médio ficou em 5,34 ms e o máximo em 37,33 ms. O jitter inclui agregação de entregas pelo navegador.

No Safe, a permanência média na fila foi 0,482 ms; despacho até envio 0,486 ms, envio até recepção pelo Worker 0,239 ms, e despacho até aplicação 0,860 ms. Da aplicação ao primeiro bloco subsequente foram 4,482 ms em média. A estimativa de transporte PCM foi 0,679 ms em 1.480 amostras, com máximo de 10,40 ms e resolução limitada pelo quantum. Render médio/P95/P99/máximo de 0,140/0,35/0,40/8,70 ms. O maior render ultrapassou o período de um bloco sem produzir frames ausentes. O pior ACK foi 5,90 ms, o pior tempo até pronto foi 16,40 ms e a materialização máxima foi 4,50 ms. Os 32 MiB lineares do WASM ficaram estáveis. A carga difere da E2.2, por isso a diferença de duração de render inclui efeitos das edições e da contenção. A instrumentação usa contadores simples e amostragem; a contribuição isolada ao tempo de CPU segue sem medição.

Na comparação final, as sessões usaram o mesmo build, velocity 48, carga mista e Worker de contenção, em sequência. Os quatro smokes Chromium e as quatro comparações PCM passaram. A tabela de carga usa mín./média/máx. de FIFO em frames, jitter em ms e render em ms. Frames ausentes somam o tempo de recuperação após esvaziar o FIFO.

| Perfil | Tempo de áudio (s) | FIFO mín./média/máx. | Jitter médio/máx. | Render média/P95/P99/máx. | Underruns / frames ausentes | Resultado |
| --- | ---: | --- | --- | --- | --- | --- |
| Performance | 18,20 | 0 / 192 / 512 | 5,35 / 26,67 | 0,152 / 0,35 / 0,40 / 0,80 | 3 / 2.560 | FAIL, experimental |
| Balanced | 18,19 | 0 / 704 / 1.024 | 5,34 / 26,67 | 0,147 / 0,35 / 0,45 / 2,10 | 1 / 512 | FAIL, experimental |
| Relaxed | 18,57 | 0 / 1.215 / 1.536 | 5,35 / 37,33 | 0,150 / 0,35 / 0,45 / 0,60 | 1 / 2.048 | FAIL, experimental |
| Safe | 18,18 | 1.024 / 1.728 / 2.048 | 5,34 / 16,00 | 0,150 / 0,35 / 0,45 / 1,40 | 0 / 0 | PASS |

Overruns, clipping e OOM ficaram em zero nas quatro execuções da tabela. **Safe é o padrão recomendado.** Os três perfis menores falharam no gate de continuidade e continuam acessíveis somente para avaliação experimental. Os 305 s do Safe verificam a condição de contenção controlada acima. A primeira matriz mostrou que carga extra do sistema pode afetar até Safe.

Para sondar priming, foi montado um segundo artefato local alterando somente `primeBlocks` de Performance de dois para um em uma cópia de `pcm.mjs`. Ambos mantiveram 512 frames de capacidade. Com `--profile performance --soak 12 --soak-only --scenario patch --velocity 48 --contention`, foram observadas 56 trocas confirmadas após startup em cada caso. O limiar menor reduziu o reset à primeira saída médio de 3,05 para 1,91 ms e o tempo médio de pronto de 9,75 para 9,09 ms. Os underruns subiram de 1 para 4 e os frames ausentes de 256 para 1.792. A capacidade máxima observada seguiu em 512 frames. O resultado sustenta manter o priming cheio, inclusive na recuperação, e manter a capacidade separada do limiar na configuração.

### Reprodução e validação

```sh
node --test labs/p4my-runtime/test/transport.test.mjs
cmake -S labs/p4my-runtime -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release
emcmake cmake -S labs/p4my-runtime -B build/wasm -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel 8
cmake --build build/wasm --parallel 8
ctest --test-dir build/native --output-on-failure
node labs/p4my-runtime/qualify.mjs build/native/p4my_offline.exe build/wasm/p4my_offline.js build/e23-results/pcm-final
node labs/p4my-runtime/test/qualifier.mjs build/native/p4my_offline.exe build/wasm/p4my_offline.js build/e23-results/qualifier-check
node labs/p4my-runtime/stage.mjs build/wasm/p4my_browser.wasm build/final-site/amy/p4my-runtime
python labs/p4my-runtime/benchmark.py build/qualified-site build/e23-results/matrix --duration 15 --response-cycles 35 --contention
python labs/p4my-runtime/benchmark.py build/final-site build/e23-results/final-matrix --duration 18 --contention --velocity 48
python labs/p4my-runtime/browser_test.py build/final-site --profile safe --soak 305 --soak-only --velocity 48 --contention --report build/e23-results/final-safe-soak.json
python labs/p4my-runtime/browser_test.py build/final-site --profile safe --response-cycles 35 --contention --report build/e23-results/final-safe-response.json
```

- **PASS** Native/WASM, dez fixtures e dois registros V2. CTest do P4 com quatro casos e interrupção de execução do qualificador. A matriz Chromium comparou 427.008 frames estéreo por perfil com Native, com diferença máxima e RMS de 0 LSB em todos os perfis. Eventos offline foram aplicados nas mesmas fronteiras de bloco.
- **PASS** Node, 12 casos de transporte, negociação, FIFO, proteção MIDI, clocks e rampa. O smoke Chromium exercitou Web MIDI, erro do Worklet, recuperação, configuração, persistência local e download do JSON.
- **PASS** Firmware de referência com `pio run -d smk-p4 -e guition-editor-8` e `python smk-p4/tests/check_blueprint_build.py --voices 8 --sound-library --unified-engine --harmony --full-factory --sound-editor --environment guition-editor-8`. Flash de 1.581.640 bytes e RAM estática reportada de 75.088 bytes.
- **PASS** Studio com `npm --prefix tools/amy-studio test` e `node tests/test_html_refs.js`. O teste byte a byte do ROM exigiu os bytes LF versionados de `juno-rom.js` em vez do checkout CRLF do Windows. Granular com CMake/CTest, `worklet_test.mjs` e `equivalence.mjs`, usando WASM da E2.2, 20 cenários e erro máximo de 0,001274.
- **PASS** Pages E2.2 em produção. Após um 404 inicial, `/amy/p4my-runtime/`, `build.json`, Studio e Granular retornaram 200. O WASM publicado confirmou MIME `application/wasm` e SHA-256 do manifesto. A prova Chromium da E2.2 iniciou áudio, selecionou patch e produziu sinal. O [deploy de referência](https://github.com/ovelhaaa/amy/actions/runs/49858623731) documenta a publicação atual.
- **PASS** [CI de qualificação P4my](https://github.com/ovelhaaa/amy/actions/runs/49862284364) e [build Pages do PR](https://github.com/ovelhaaa/amy/actions/runs/49862284448) na revisão de implementação.
- **NOT RUN** Smoke E2.3 em produção. O deploy acontece depois da integração. O workflow mantém os endereços existentes e verifica hash, MIME, catálogo, playback e seletor após publicar. O CI de PR roda os quatro smokes e preserva o ensaio de 305 s do Safe. `workflow_dispatch` com `full_profiles` executa a matriz completa fora do caminho rotineiro dos PRs.
- **MANUAL** SMK25 V2, loopback físico e teste auditivo com saída com fio.

## Procedimento manual com SMK25 V2

1. Abra o [Live Lab](https://ovelhaaa.github.io/amy/p4my-runtime/) em Chrome ou Edge após a integração da E2.3. Use a página local montada com `stage.mjs` para testar a revisão do PR.
2. Selecione no sistema a saída de áudio do navegador. Use fones ou caixas com fio. Conecte o SMK25 V2 via USB, clique **Ativar Web MIDI**, conceda acesso e selecione o controlador e o canal ou Omni.
3. Selecione o perfil **Safe**, carregue o patch FM #128 e clique **Start Audio**. Aguarde **Ativo**. Toque notas isoladas, acordes de oito notas, arpejos manuais rápidos e retriggers. Segure uma nota, pressione sustain, solte a nota e depois o pedal. Confira pitch bend e retorno ao centro.
4. Alterne FM #128 e Juno #0, inclusive com notas ativas e depois de tocar com delay. Escute o início e a cauda, e registre glitches, clicks, pausas e atraso percebido. Desconecte com sustain e uma nota ativos. O contador deve voltar a zero e uma nota nova deve funcionar após reconectar e selecionar a entrada, caso o ID tenha mudado.
5. Antes de trocar de perfil, clique **Stop Audio**. Repita com cada perfil disponível usando o mesmo dispositivo, patch, ganho e sequência. Anote o perfil, navegador, saída e eventuais falhas. Use **Exportar JSON** e guarde um arquivo por sessão. O monitor deve mostrar canal e bytes esperados, a saída deve permanecer em estéreo, e a contagem de notas deve voltar a zero.
6. Para futura medição física, capture no mesmo gravador uma referência elétrica de emissão do Note On e a saída analógica com fio. Use um emissor ou sonda que registre um pulso digital no instante conhecido da emissão do MIDI e mantenha as duas trilhas no mesmo relógio ADC. Calibre o atraso do gravador e repita pelo menos 200 vezes com o mesmo patch, dispositivo e perfil. Registre limiar, resolução e distribuições separadamente dos valores WebAudio.

O ensaio SMK25, a saída física, a reprodução no P4 e a avaliação auditiva dos clicks ainda exigem hardware. Para pinagem, DAC, display e VBUS, vale a documentação de montagem do firmware.

## E2.4 — Parameter Contract

Usar a ABI tipada já compartilhada para publicar IDs, unidade, domínio, curva, valor original e disponibilidade por família. Evoluir confirmação e read-back com IDs estáveis e revisões de patch, editor e FX. Exercitar vetores de domínio, compatibilidade e paridade Native/WASM/Chromium antes de ampliar o painel do Studio.
