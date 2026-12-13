# P4my Studio — plano diretor (E0)

Status: proposta técnica E0, 2026-12-13. Baseline auditada: `2225c645e7bfa8449752386323780b4853e3f3de` (main, 1.2.160). A inspeção foi estática; não é certificação de áudio, navegador ou placa.

## Objetivo

Transformar o AMY Studio existente em editor/librarian oficial do P4my: projetar timbres no computador, tocar pelo SMK25, ouvir o mesmo comportamento musical do sintetizador, preparar FX e performance, salvar, reabrir e transferir presets sem recompilar o firmware. Preservar o firmware funcional e o Granular Lab independente. Suporte completo significa todos os controles **admitidos pelo perfil do firmware**, não prometer que todo recurso do AMY genérico é exportável ao P4.

## Princípios

- Uma fonte semântica de verdade para IDs, unidades, limites, disponibilidade, defaults e aplicação; aproveitar contratos e código C/C++ existentes.
- Separar timbre, contexto de performance, configurações do dispositivo e assets. Não confundir edição, preview e persistência.
- UI não define semântica de DSP. Nenhum controle operacional sem efeito observável e restauração; recursos não implementados ficam explicitamente indisponíveis.
- Perfil P4 como referência; qualquer modo AMY experimental deve ser identificado como tal e não exportar silenciosamente recursos incompatíveis.
- Preservar UI atual durante a fundação; melhorias visuais após integridade funcional. Sem mudanças de firmware nesta E0.
- Manter um único código-fonte de frontend em tools/amy-studio; docs/studio é cópia de publicação, sincronizada por CI.
- Não marcar hardware como validado sem evidência física. Nenhuma migração destrutiva de NVS.

## Roadmap e gates

| Etapa | Entrega | Gate para avançar |
| --- | --- | --- |
| E0 | Inventário, arquitetura, contrato, validação | revisão dos documentos; nenhuma alegação de teste executado |
| E1 | Estado central e regressões de áudio/carregamento | factory+overrides, undo/redo, zero, startup e import round-trip testados; sem falso sucesso |
| E2 | P4-compatible native/WASM adapter, manifesto | mesma ROM, configuração, eventos e capacidades; render comparável; prova de conceito de codec/portabilidade |
| E3 | Juno | parâmetros admitidos, leitura/aplicação real, restore e evidência de áudio |
| E4 | FM | 32 algoritmos admitidos, seis operadores, topologia nativa, múltiplas vozes; SysEx validado ou explicitamente limitado |
| E5 | FX, modulação, macros | limites e comportamento compartilhados; BPM/delay sync e rotas sem perda |
| E6 | Presets e Librarian | export/import independente de slot, round-trip com codec firmware, rejeição segura de incompatíveis |
| E7 | Performance | Harmony, Chord Assist/Harmonic Pads, arp, patterns, scenes, lock e ownership de notas |
| E8 | Sampler e granular | reutilizar Granular Lab, assets e parâmetros transferíveis conforme capacidades reais |
| E9 | Transporte | handshake, confirmação e read-back, timeout, cancelamento, conflito, persistência e recuperação |
| E10 | Qualificação | CI native/WASM/browser, testes de placa e avaliação musical; relatório de limitações |

As etapas podem ser subdivididas; E2 deve investigar portabilidade cedo. E6 precede a transferência de gravação real. E9 pode oferecer comunicação somente leitura anteriormente, sem prometer gravação. Não exigir igualdade bit a bit entre arquiteturas se a tolerância musical for fundamentada.

## Próxima tarefa executável: E1

Trabalhar em branch separada de E0. Ler estes cinco documentos e verificar cada finding contra a revisão atual. Manter escopo em integridade do Studio, não portar runtime inteiro, não redesenhar UI, não modificar firmware, não alterar codecs NVS, não reescrever docs/studio manualmente.

1. Criar harness Node (runner nativo ou ferramenta justificada) para estado, bridge e importação usando spy de comandos. Teste de browser separado quando disponível. Primeiro reproduzir falhas atuais.
2. Representar explicitamente tipo de origem do patch (factory, custom, imported wire/legacy); não usar presença de engine_patch como discriminante implícito. Carregar base antes de aplicar somente overrides ativos em ordem determinística; preservar defaults nativos quando não editados. Tratar wire legado sem perder parâmetros ou ocultar incompatibilidade. Se não houver tradução segura, falhar de modo explícito. Não inventar mensagens AMY: validar contra parser e API reais.
3. Consolidar mutation/undo/redo/import e apply numa transação lógica. Valores zero válidos não viram defaults; validar tipo, finitude, unidade e limites antes de mutar. Drag/coalescing com um undo por gesto; macros e efeitos preservados. Não dar suporte fictício aos módulos ainda fora do contrato; desabilitar ou marcar como experimental. Estado desejado/aplicado e erros observáveis.
4. Bridge: distinguir módulo disponível, engine inicializado e saída ativa; startup single-flight, gesto de usuário, nenhuma nota perdida silenciosamente. Desabilitar controles/indicar pendência antes de readiness, garantir replay ordenado de estado válido, tratar rejeição. Não anunciar playing ou sucesso sem confirmação. Remover waveform/spectrum sintéticos ou separá-los como demo explícita (não dado medido). Ler taxa real quando API permitir; caso contrário desconhecida.
5. Importação .s3p/JSON como legado local: validar tamanho, versão, estrutura, valores, nome e tipo; rejeitar malformado sem mudar patch; sem prometer compatibilidade P4. Exportar snapshot canônico das funcionalidades admitidas e testar reimportação. Hardware legacy: impedir falso sucesso e escrita automática/perigosa no P4; transferência real é etapa posterior.
6. CI: incluir testes do Studio em PRs que alteram tools/amy-studio/** e dependências relevantes, mantendo deploy de Pages e testes existentes. Browser smoke deve verificar áudio de verdade se executável; se não, declarar lacuna e fornecer reprodução.
7. Relatório E1: lista de bugs reproduzidos/corrigidos, matriz de controles alterada, comandos de teste e resultados reais, riscos, limitações e decisões. Não declarar fidelidade P4 ou importação física comprovada.

### Critérios mínimos de aceitação E1

- Factory base sem overrides conserva o timbre original; factory editado restaura cutoff/ADSR/FX realmente admitidos após reload/import e undo/redo.
- Patch custom não cai involuntariamente na seleção factory; import legado com wire e engine_patch não ignora silenciosamente wire.
- Zero permitido em parâmetros de teste permanece zero; enum inválido, NaN, tipo incorreto ou versão desconhecida não muda estado.
- Editar, exportar e reimportar preserva snapshot e sequência semântica; nenhum campo não suportado descartado silenciosamente.
- Inicialização concorrente não inicia duas saídas; falha/timeout não aparece como tocando. Estado não é enviado para um motor indisponível sem indicação.
- Testes automatizados de regressão e build/CI relatados sem falsos passes. Sem alterações de DSP, firmware, NVS ou integrações granular existentes.

## Documentos complementares

- [Matriz de capacidades](STUDIO_CAPABILITY_MATRIX.md)
- [Arquitetura](STUDIO_ARCHITECTURE.md)
- [Contrato de presets](STUDIO_PRESET_CONTRACT.md)
- [Validação](STUDIO_VALIDATION.md)
