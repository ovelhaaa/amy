# G4.A · Integração do P4my

Auditoria de 9 de dezembro de 2026. O alvo explícito da G4 é o Guition ESP32-P4 de 800 × 480. O [specs.md](../specs.md) descreve o SMK-S3 de 284 × 76. A candidata G4 usa o perfil granular opt-in já existente do P4my e os fluxos do SMK-S3 seguem fora do perfil de compilação escolhido.

## Dependências verificadas

`git fetch origin --no-tags` confirmou o HEAD auditado `1b3ec6ba5863ec6c58333ef2f672ee67bfb1de2e`. Cada head abaixo é ancestral do próximo. As três primeiras PRs granulares estavam em rascunho e a #52–#54 estavam abertas e prontas para revisão na resposta direta da API.

| PR | Escopo | Base remota | Head |
| --- | --- | --- | --- |
| [#48](https://github.com/ovelhaaa/amy/pull/48) | Harmonic Pads A.1 | `feature/smk-p4-harmonic-pads-019a` | `dd3e7b7e` |
| [#49](https://github.com/ovelhaaa/amy/pull/49) | G0 | `feature/smk-p4-harmonic-pads-019a1` | `5153032c` |
| [#50](https://github.com/ovelhaaa/amy/pull/50) | G0.1 | `codex/p4my-g0-audio-capture` | `19c3f668` |
| [#51](https://github.com/ovelhaaa/amy/pull/51) | G1 | `codex/p4my-g01-recording` | `ddc61495` |
| [#52](https://github.com/ovelhaaa/amy/pull/52) | G2 | `codex/p4my-g1-playback` | `b4bf7571` |
| [#53](https://github.com/ovelhaaa/amy/pull/53) | G3 | `codex/p4my-g2-sampler` | `60fecd6d` |
| [#54](https://github.com/ovelhaaa/amy/pull/54) | G3.1 | `codex/p4my-g3-granular` | `1b3ec6ba` |

A G3.1 já contém a UI 018d1 (`ff2f098d`) e Harmonic Pads 019a/019a1 (`53da8811`, `dd3e7b7e`). A comparação com a linha de splash encontrou 57 commits exclusivos da G3.1 e seis exclusivos do splash, com ancestral comum `d5b8200e`. O splash acrescenta animação, regras de inicialização, identidade visual, diagnóstico e testes. O ensaio `git merge-tree --write-tree 1b3ec6ba origin/codex/p4my-boot-splash` detectou conflito em `blueprint_test_suite.cpp` e convergência automática em CMake, Settings, adaptador e standalone. Esses pontos precisam de revisão de comportamento na integração. O README da base contém marcadores de conflito já versionados.

`origin/main` em `836de360` diverge desde `13571860`, com 438 commits exclusivos da G3.1 e dois exclusivos de main. Os dois commits de main tratam da versão 1.2.159. A atualização em main precisa ser preservada na futura PR de integração. As PRs #43–#47 de sequenciador e cenas também estão abertas, com bases empilhadas próprias. Uma PR histórica pode ter sido incorporada por ancestralidade ou por outro caminho, então a ordem deve considerar commits e funcionalidades efetivamente exclusivos antes de retarget ou fechamento.

## Workflow e revisão

- #49, #50 e #51 apresentam falhas do workflow SMK-P4 nos heads auditados. Revise os jobs antes de tratá-las como regressões da G4. [G0](https://github.com/ovelhaaa/amy/actions/runs/47893985857) · [G0.1](https://github.com/ovelhaaa/amy/actions/runs/47926352263) · [G1](https://github.com/ovelhaaa/amy/actions/runs/47960946809)
- #52 apresenta falha no workflow SMK-P4 do head auditado. [Firmware](https://github.com/ovelhaaa/amy/actions/runs/48134450342)
- #53 tem execução granular bem-sucedida e execução SMK-P4 com falha. A revisão apontou bend ausente em notas sustentadas no Web MIDI. A G3.1 passou a manter ownership após soltar a tecla e exercitou esse cenário no laboratório. [Granular](https://github.com/ovelhaaa/amy/actions/runs/48167178947) · [Firmware](https://github.com/ovelhaaa/amy/actions/runs/48167178901) · [Comentário](https://github.com/ovelhaaa/amy/pull/53#discussion_r4848232319)
- No head exato da #54, a CI granular e o workflow de Pages concluíram com sucesso. A API de review threads acessível com o conector retornou lista vazia na #54. [Granular](https://github.com/ovelhaaa/amy/actions/runs/48336603374) · [Pages](https://github.com/ovelhaaa/amy/actions/runs/48336603394)

## Consolidação proposta

1. Revisar a lacuna entre a base de Harmonic Pads/UI e main, incluindo #48 e as linhas em aberto #43–#47. Resolver a divergência do README na revisão da integração.
2. Revisar e testar a pilha na ordem #49 → #50 → #51 → #52 → #53 → #54. Ao consolidar a ancestralidade, preservar os commits compartilhados para evitar reintroduzir as mesmas mudanças sob hashes diferentes.
3. Partir da ponta G3.1/G4 para uma candidata separada, integrar os seis commits do splash e reconciliar os dois commits exclusivos de main. Resolver o conflito mantendo a cobertura de entrada, navegação e splash dos dois lados.
4. Rodar firmware AMY/PCM/GRAIN, previews LVGL, regressões Harmonic Pads, Arp, Sequencer e cenas, e o workflow que empacota Studio e Granular Lab. Propor a candidata em PR revisável para main após os gates.

## Pages

Em main, o workflow atual publica o Studio. A versão da #54 mantém um artefato único com Studio e Granular Lab e restringe o deploy a `refs/heads/main` pelo environment `github-pages`. A rota pública `/amy/granular/` retornou HTTP 404. A execução pública de build de PR é evidência de empacotamento. A configuração administrativa de Pages e a proteção do environment requerem acesso à administração do repositório.

Para publicar, aprovar e incorporar a integração que inclui o workflow da #54 à main, conferir que Settings → Pages usa GitHub Actions e liberar eventual aprovação do environment. Deixar o push em main iniciar a publicação ou executar manualmente o mesmo workflow selecionando main. O próprio job verifica Studio, MIME `application/wasm`, manifesto e SHA publicado. Depois executar o smoke interativo no endereço publicado. [Workflow](../.github/workflows/deploy-pages.yml) · [Rota pública](https://ovelhaaa.github.io/amy/granular/)
