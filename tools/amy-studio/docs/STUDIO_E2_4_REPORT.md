# P4my Studio E2.4

A E2.4 entrega o contrato v1 com 61 parâmetros, leitura e edição no Live Lab, correções de propriedade MIDI e uma captura reproduzível da saturação do Juno #0. A base é `a7d4eb1768171d67f274bf96a311d7df62901bee`, ponta da E2.3 com a correção `40b38d98` no histórico. O [PR #68](https://github.com/ovelhaaa/amy/pull/68) estava integrado e o [PR #69](https://github.com/ovelhaaa/amy/pull/69) aberto na verificação inicial. O [PR draft #71](https://github.com/ovelhaaa/amy/pull/71) usa a branch do #69 como base.

## Arquitetura e cobertura

- O registro compilado pelo Sound Editor fornece os domínios do firmware e os descritores da ABI. O manifesto do WASM alimenta o Inspector. A ABI publica revisões, disponibilidade, valores original, manual e efetivo e a máscara de overrides. Estado solicitado e falhas permanecem visíveis por sequência. [Contrato e evolução](PARAMETER_CONTRACT.md).
- O contrato tem 33 parâmetros FM, 15 Juno e 13 compartilhados. São 14 de operador, 12 de envelope de operador, 6 de performance de operador, 5 de mixer, 5 de modulação, 4 de filtro, 4 de envelope, 4 de LFO, 3 de delay, 2 de oscilador, 1 de performance e 1 de topologia. A edição depende do patch materializado. [Matriz por superfície](PARAMETER_COVERAGE.md).
- A propriedade local de Note On e Sustain On se vincula à sequência admitida. Recusa ou expulsão descarta todos os proprietários daquele comando, e uma nota pode ser tentada novamente. ACKs antigos não recriam propriedade. Uma liberação de canal MIDI preserva proprietários locais sobrepostos. A proteção da fila para liberações e a recuperação por Panic continuam ativas.
- O perfil `guition-editor-8` mantém 48 kHz, 256 frames, oito vozes, 64 osciladores e 229 patches. V2 preserva 160 bytes e o codec do firmware. O Worker mantém a instância exclusiva, e o AudioWorklet continua consumindo PCM. Os taps no núcleo AMY só compilam com a opção diagnóstica. O Studio legado e o Granular Lab usam seus próprios caminhos já existentes. A referência de 128 frames do `specs.md` pertence ao alvo SMK-S3.

## Ganho

O replay da captura a velocity 96 reproduziu no Native as 1.076 amostras no teto contadas pelo Chromium. O pico pré-PCM16 de 1,63048 FS surgiu depois do filtro do Juno #0 durante edições de cutoff. Com o cutoff original, a mesma sequência ficou em 0,57232 FS e zero amostras no teto. Com delay desligado, houve 1.082 amostras no teto. O master recebeu PCM já saturado e atenuou a saída a menos de 0,25 FS naquele replay. A matriz adicional executou 609 condições, incluindo os 229 patches admitidos. O DSP padrão preserva a sonoridade da E2.3. [Reprodução, ablações e métricas](GAIN_QUALIFICATION.md).

## Validação

O CI Linux aprovou a [qualificação do runtime e o ensaio Safe de 305 segundos](https://github.com/ovelhaaa/amy/actions/runs/49892420114/job/153756667397), o [firmware de referência](https://github.com/ovelhaaa/amy/actions/runs/49892420114/job/153756667031) e o [build do artefato Pages](https://github.com/ovelhaaa/amy/actions/runs/49892420297/job/153756668091) no commit de código `b0fa0695`. A publicação Pages ficou fora do ensaio do PR.

| Resultado | Comando ou ensaio |
| --- | --- |
| PASS | Native e WASM via CMake/Ninja e Emscripten 4.0.22. `ctest --test-dir build/native --output-on-failure` passou 5/5, incluindo contrato, factory, PCM do editor, USB musical e NVS V2. |
| PASS | `node --test labs/p4my-runtime/test/transport.test.mjs` passou 16/16, incluindo expulsão de Note On, Sustain On recusado ou expulso, ACK obsoleto e liberação com fontes sobrepostas. |
| PASS | `node labs/p4my-runtime/qualify.mjs build/native/p4my_offline.exe build/wasm/p4my_offline.js build/e24-parity` comparou 13 fixtures e dois registros V2 cruzados. Os dez PCMs históricos também foram byte a byte iguais ao baseline Native. |
| PASS | `python labs/p4my-runtime/browser_test.py build/verified-site --reference <run>` comparou continuidade das 13 fixtures Native com o AudioWorklet no Chromium, com 0 LSB e RMS de diferença zero. O smoke validou edição, erro de domínio, restauração, exportação do Inspector, MIDI injetado e Panic. |
| PASS | `node labs/p4my-runtime/test/qualifier.mjs ...` verificou rejeição de relatório antigo após interrupção. `python smk-p4/tests/generate_factory_library.py --check` conferiu o catálogo. |
| PASS | `npm --prefix tools/amy-studio test`, `make deploy-web TARGET= PYTHON=python`, `node tests/test_html_refs.js` e `python tools/amy-studio/test/browser.py` sobre os assets gerados. O gerador ROM regravou LF no checkout Windows para a comparação de bytes. |
| PASS | Granular Lab em Chromium com WAV, Hold/Freeze, Web MIDI injetado e exportações. CTest, `build_web.py --fixtures`, `worklet_test.mjs` e `equivalence.mjs`. Vinte cenários, erro máximo de 0,001274. |
| PASS | `pio run -d smk-p4 -e guition-editor-8` e auditoria `check_blueprint_build.py --voices 8 --sound-library --unified-engine --harmony --full-factory --sound-editor --environment guition-editor-8`. |
| PASS | Assets Pages gerados e validados localmente para Studio, Granular e Live Lab. O WASM do Live Lab foi verificado por hash e servido com MIME `application/wasm`. |
| FAIL | Safe em Chromium por 305,39 s a velocity 48, sem contenção sintética, com 1 evento de underrun, 512 frames ausentes, 0 overruns, 0 amostras no teto e OOM 0. Pico observado L/R 0,24997/0,24997, notas/pedal no fim 0/0. |
| FAIL | Dois ensaios Safe com contenção, a velocity 48 e por mais de 305 s, tiveram 3 e 1 underruns e 2.304 e 1.536 frames ausentes, respectivamente. Ambos terminaram com clipping, overruns e OOM em zero. |
| MANUAL | Placa P4, saída DAC/I²S e SMK25 físico. O smoke Web MIDI injeta pacotes. Para placa, siga o [procedimento de bancada](STUDIO_E2_3_REPORT.md), verifique retorno a zero de notas/sustain após desconexão e confirme reconexão e estéreo a 48 kHz. |

### CPU e memória

O candidato mediu 0,138 ms de renderização média, p95 de 0,350 ms e máximo de 5,80 ms no ensaio sem contenção sintética. A referência histórica E2.3 com contenção mediu 0,140 ms, p95 de 0,350 ms e máximo de 8,70 ms. Nas tentativas E2.4 com contenção, a média ficou entre 0,147 e 0,161 ms, p95 de 0,350 ms e máximos de 9,70 e 28,10 ms. A carga concorrente da máquina variou entre sessões. Os números estabelecem a estabilidade observada em cada ensaio e deixam a equivalência de desempenho sob contenção em aberto.

Reteste sequencial no mesmo host, a velocity 48 e sem contenção sintética.

| Build | Segundos | Underruns | Frames ausentes | Overruns | Média DSP em ms | Máximo DSP em ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| E23 | 305,18 | 0 | 0 | 0 | 0,142 | 15,10 |
| E24 | 305,58 | 1 | 512 | 0 | 0,143 | 6,90 |

O WASM conserva 32 MiB de memória linear e o arquivo ganhou 14.218 bytes em relação ao asset E2.3 verificado. A compilação do firmware registrou a mesma RAM estática de 75.088 bytes, com acréscimo de 6.506 bytes de flash. A contagem de memória do browser cobre a memória linear do WASM.

## Aceitação

| Critério | Resultado |
| --- | --- |
| Registro canônico, IDs estáveis e regras de evolução | PASS |
| Descritores, revisões, rejeições, disponibilidade e estado Native/WASM | PASS |
| Edição, readback, reset e distinção de default/original/solicitado/aplicado | PASS |
| Propriedade MIDI e regressões sob congestionamento | PASS |
| Saturação localizada por replay e ablações | PASS |
| Inspector com runtime real e snapshot JSON | PASS |
| Compatibilidade dos presets V2 | PASS |
| Builds e regressões locais | PARTIAL |
| Estabilidade Safe sob contenção e ausência de regressão crítica | PARTIAL |

Os ensaios preservam Safe como opção padrão e mantêm os demais perfis experimentais. A E2.5 pode usar a captura do Juno #0 para qualificar uma transição de cutoff que preserve dinâmica e paridade, além de repetir a comparação de agendamento com o baseline e o candidato no mesmo host sob carga controlada. A validação física permanece pendente. [Resultados em JSON](STUDIO_E2_4_RESULTS.json).
