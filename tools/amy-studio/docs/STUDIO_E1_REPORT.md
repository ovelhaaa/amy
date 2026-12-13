# E1 — Studio State & Audio Integrity

13/12/2026 · Base `main` em `2225c645`. Os cinco documentos E0 foram lidos em `docs/p4my-studio-e0` (`3add5733`), cuja única diferença era a documentação. A branch E1 parte diretamente da base. O perfil é AMY Web local experimental. Firmware, DSP, NVS, Granular Lab e a cópia publicada permanecem fora do diff.

## Reprodução antes das correções

O primeiro conjunto de dez casos em `node tools/amy-studio/test/e1.test.js` falhou nos dez cenários originais. S05 e S06 também expuseram APIs de gesto/importação inexistentes. O harness evoluiu durante a correção. Os spies medem chamadas JS. Não representam áudio ou placa.

| Caso | Evidência na base | Correção e limite |
| --- | --- | --- |
| S01–02 | K0 seguido de h0.25 e k0 sobrescrevia FX. Depois de undo, o objeto mostrava 550 Hz mas só saíam K e FX fixos. | K primeiro, grupos ativos em ordem fixa. O barramento sobrevive à troca de instrumento, então a restauração neutraliza FX residuais se o novo preset não os definir. |
| S03 | Init com wire e engine_patch 0 enviava i1iv8K0Z e ignorava wire. | Custom aloca iv8in1. Factory usa ID explícito. Wire importado, inclusive SysEx pré-traduzido, é identificado e recusado integralmente. |
| S04–05 | Damp 0 virava 0.40. Enum 99 entrava no estado. Drag sem histórico e macro deixavam a pilha vazia. | Validação antes da emissão e do histórico. Um undo por gesto, macro e destino no mesmo snapshot, redo invalidado ao editar. |
| S06–07 | O decoder aceitava versão 2. O handler instalava o JSON diretamente e anunciava sucesso. | Candidato isolado, confirmação local, exportação canônica e tentativa única de restauração se o envio falhar. |
| S08–09 | Três starts simultâneos. Sem função de saída, retorno true e evento playing. Taxa fixa de 44100 e arrays sintéticos de 512/256 bytes. | Gesto, uma inicialização compartilhada, contexto running e relógio AMY avançando. Sem analyser os dois métodos retornam null. |
| S10 | Porta de teste sem ACK permitia patch_save e retorno true. O teste histórico exigia patch_select automático e oscilador v7 absoluto. | Transporte legado bloqueado inclusive com flag de conexão forçada. Teste histórico atualizado para exigir ausência de escrita, preservar catálogo e verificar destino relativo. |
| S11–12 | Catálogo 0 indicava cutoff 4000 e ataque 25. A ROM contém 179.93 e 30. No primeiro smoke com Panic houve Note Off duplicado. | Valores nativos gerados da ROM, UI refeita do snapshot sem reemitir eventos. Soltar teclas antes do reset elimina o erro observado. |

A inspeção confirmou também a tradução incompleta do painel Juno, os índices de modulação compartilhados e sobrescritos, os destinos FM absolutos, as métricas fixas do OLED e a ausência de teste funcional do Studio no workflow. Os painéis sem contrato ficam indisponíveis. Não se inferiu cobertura polifônica ou acústica desses módulos.

## Matriz de controles

`node tools/amy-studio/test/inventory.js` emite JSON para 48 IDs de parâmetros, envelopes e macros. Verifica intervalos HTML, fronteiras, persistência e prefixos contra `src/amy_api.generated.js`. São 32 IDs habilitados em pelo menos uma família e 16 indisponíveis. As demais áreas da aplicação são tratadas abaixo.

| Domínio | Perfil e destino |
| --- | --- |
| Factory | 0–127 Juno e 128–255 DX7 do catálogo local. Sem edição, K preserva a estrutura nativa. Os cinco extras ficam fora da seleção. |
| Custom | Um oscilador por voz. Wave 0–5, duty e feedback são parâmetros genéricos experimentais, cujo efeito depende da forma de onda. |
| Filtro e EG0 | Custom e Juno, i1v0, G/F/R/T/A. Hz e tempos em ms arredondados no wire, sustain linear. O grupo A usa os demais tempos nativos ao editar um ponto. Valores nativos podem exceder a faixa de edição. |
| FX e volume | h reverb, k chorus, M echo, x EQ, V volume. Grupos por barramento. Valores em dB para EQ, ms para delay, Hz para rate. |
| Macros | Rotas locais em 0–100, habilitadas só com destino disponível. Posições preservadas sem reexecutar rotas durante restore. |
| Fora do snapshot | EG1, mod matrix, portamento, filter env, editores especializados, SysEx, cenas, samples, WAV e hardware indisponíveis. Sequencer, pads, layers e MIDI são experimentais e externos ao patch. Banco D de FX bloqueado. |

Referências verificadas em `src/parse.c`, `src/patches.c`, `src/patches.h`, `src/amy.h`, `src/api.c`, `src/libminiaudio-audio.c` e nos bindings de `docs/amy.js`. Sem v0 explícito, uma alteração em i1 pode atingir todos os osciladores da voz. O teste `node tools/amy-studio/test/rom.js` detecta deriva nos 128 registros Juno. Regenerar com `--write` após revisar mudanças na ROM.

## Importação e falhas

S3P local usa bytes 53 33 50 01 em hexadecimal e JSON UTF-8. Limite de 65536 bytes inclusive cabeçalho. JSON direto também aceito. Snapshot amy-studio versão 1 contém origem, id, nome, macros e overrides. Legado plano exige basePatch inequívoco ou origem custom. Sem máscara histórica, valores idênticos ao catálogo antigo são considerados originais. Não há como reconstruir uma edição que coincidia com esse catálogo. Campos desconhecidos, dependências ou valores incompatíveis, versões futuras e wire arbitrário são recusados. A confirmação permite cancelar. O original fica intacto.

desiredRevision e appliedRevision distinguem edição de envio síncrono. send_wire retorna void. A revisão enviada não certifica aplicação pelo DSP. Erro parcial conserva o histórico e sinaliza pendência se a compensação falhar. Durante startup a fila aceita até 256 mensagens MIDI, com replay do estado antes das notas. Panic limpa a fila. Falha, excesso ou evento antes do gesto gera aviso. Timeout de 5 s não autoriza criar uma segunda saída ainda em voo. Uma chamada nativa que nunca resolve pode exigir recarregar a página. A detecção do AudioContext depende de miniaudio.devices no build atual.

## Validação local

Linux, Node 24.22.3, Python 3.12.14, Playwright 1.62.0, Chromium 156.0.8078.79. Comandos a partir da raiz.

| Estado | Comando e resultado |
| --- | --- |
| PASS | `npm --prefix tools/amy-studio test` verificou ROM, inventário, 17 testes Node e `tests/test_synth_parity.js` adaptado. |
| PASS | `node tests/test_html_refs.js` e `git diff --check`. |
| PASS | `PORT=3145 node tools/amy-studio/server.js` e em outro terminal `CHROMIUM=/usr/bin/chromium python tools/amy-studio/test/browser.py`. A execução final usou a cópia sincronizada como no Pages em diretório temporário, porta 3146 e `STUDIO_URL=http://localhost:3146/docs/studio/index.html`. |
| BLOCKED | `make deploy-web` em árvore limpa temporária chegou a emcc ausente, erro 127. A instalação de Emscripten 4.0.22 pelo emsdk recebeu HTTP 403 de storage.googleapis.com, inclusive ao solicitar só o compilador. |
| NOT RUN | Deploy de produção e testes locais de firmware e Granular Lab. |
| MANUAL | Placa, SMK25, USB, I²S, DAC e persistência física não ensaiados. |

O smoke usou o WASM versionado, SHA-256 `78023d48bec4dd2f1b91ca8b211df896d41b56918bfc2a6cab5b0d11368b2481`. O teste isola fontes externas e verifica erros de console e página. A primeira navegação sem isolamento registrou falha de rede no Google Fonts. Saída WebAudio observada a 48000 Hz. Picos absolutos de blocos Int16 lidos por get_output_buffer após o bleep, nota, soltura, segunda nota e Panic foram 0, 2224, 0, 2198, 0. Critério de sinal acima de 100 e repouso abaixo de 10% da menor nota. Nenhum erro de console/página no smoke final. Não mede continuidade, latência, áudio analógico ou equivalência P4.

O teste arrastou o knob, desfez e refez, baixou S3P, trocou para custom e reimportou o arquivo. get_synth_commands(1) retornou iv10in6, F549.999, A15,,1355,0.354,232,0 e h0.400,0.85,0.5,3000. A primeira asserção textual para F550 falhou. A leitura numérica tolera 0,01 Hz pela conversão interna de frequência. O snapshot JS continua comparado exatamente.

O workflow deploy-pages inclui os caminhos do Studio e dependências, roda Node e testa a cópia sincronizada após make deploy-web. Playwright Python 1.62.0 (Microsoft, Apache-2.0, PyPI, somente testes) usa o Chrome do runner. Não adiciona dependência ao firmware ou ao frontend. O resultado do CI remoto é separado dos testes locais. Próximo passo técnico é qualificar o adaptador compartilhado na E2.

## GitHub Actions

[Execução 49174324644](https://github.com/ovelhaaa/amy/actions/runs/49174324644) em 34834e21 — PASS em Node, compilação WASM com Emscripten 4.0.22 e referências HTML. FAIL na instalação do Chromium pelo Playwright 1.55.0, sem suporte ao Ubuntu 26.04. Smoke e etapas Granular posteriores não executados nessa tentativa. A correção usa a versão local do Playwright e o Chrome do runner, verificando explicitamente o executável.

[Execução 49174539850](https://github.com/ovelhaaa/amy/actions/runs/49174539850) em fe170e7c — PASS no job build. Passaram os 17 testes, verificações complementares, make deploy-web, smoke da cópia sincronizada, CTest granular (1/1), worklet granular e upload do artefato Pages. Chrome 158.0.8127.88, 48000 Hz, picos PCM 0 / 2391 / 0 / 2113 / 0, sem erros de página ou console. Leitura após reimportação com F549.999 e A15,,1355,0.354,232,0. O deploy de produção foi pulado pela condição do PR. O [Arduino CI em 34834e21](https://github.com/ovelhaaa/amy/actions/runs/49174324671) também compilou os quatro alvos. Compilação não comprova funcionamento físico.


## Follow-up — suspensão e Note Off

A revisão P2 identificou que o Note Off e o Panic eram descartados durante a suspensão de WebAudio e a retomada automática não restaurava o estado de reprodução da bridge. A política adotada é fail-silent: interrupção envia reset de todas as notas e sustain pela API de controle já inicializada; liberações durante a suspensão são cobertas por esse reset e novos Note On não são reproduzidos posteriormente por uma retomada automática. Se o envio do reset falhar de forma observável, ele permanece pendente e deve ser reenviado antes de replay e MIDI. A retomada automática usa a mesma saída e os checks de relógio/contexto e restaura o patch desejado. Notas mantidas antes da interrupção precisam ser tocadas novamente. A confirmação é de envio, não ACK do DSP.

Reprodução isolada com API de controle simulada no código anterior: Note Off recusado, nenhum reset enviado, isPlaying permaneceu falso depois de resume. Três cenários focados passaram com a bridge corrigida em harness JS isolado: suspensão/liberação/Panic/retomada; falha de reset e retry antes de replay; Note Off antes de statechange. Foram adicionadas regressões correspondentes à suíte Node e um cenário de suspensão/retomada com PCM real ao smoke Chromium. A execução integral de Node/Chromium e WASM recompilado deste follow-up depende do CI; não foi executada localmente nesta revisão. Não houve mudanças de firmware, DSP ou codecs.
