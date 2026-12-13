# P4my Studio — contrato de presets e portabilidade (E0)

Status: proposta; nenhum formato portátil P4 novo está implementado ou homologado nesta etapa. A extensão, envelope e transporte finais serão definidos no spike E2 e consolidados na E6. Não confundir arquivo portátil, payload de codec e registro NVS.

## Estado atual

O Studio exporta .s3p com bytes S3P + versão 1 e JSON; .s3s usa S3S + JSON; .s3b e gerador C++ pertencem ao ecossistema S3. [hardware-sync.js](../js/hardware-sync.js) não transfere efetivamente o blob .s3p ao firmware: prepara para log e envia patch_save. Não há evidência de que esses formatos sejam lidos pelo P4my.

O P4 utiliza [user_presets.h](../../../smk-p4/components/amy_runtime/user_presets.h), [user_presets_v2.h](../../../smk-p4/components/amy_runtime/user_presets_v2.h), [user_preset_nvs_v2.h](../../../smk-p4/main/user_preset_nvs_v2.h) e codecs relacionados. V1 (128 bytes) e V2 (160 bytes) incluem metadados, IDs, máscaras, validação, sequência, CRC e compatibilidade ROM; V3 envolve V2 com posições de macros e CRC adicional; V4 admite overrides de rotas. FX têm registro separado ([fx_state.h](../../../smk-p4/components/amy_runtime/fx_state.h)); cenas têm contratos e referências próprias. Há 16 slots de usuário no contrato de edição. Não assumir que basta concatenar registros para criar arquivo importável.

## Envelope portátil — requisitos normativos de projeto

O arquivo deve carregar identidade de formato e versão, perfil/capability revision, revisão/identidade de ROM quando requerida, tipo de conteúdo, metadados, payload validável e integridade. Separar patch (origem, família, overrides estáveis e macros/rotas) de FX, scene, pattern, global config e assets; presença de domínios explícita. Guardar unidades canônicas; tipos, nomes e limites seguem fonte C++. Não serializar ponteiros, endereços de osciladores, ABI padding, IDs temporários, NVS slot/bank ou sequence como identidade portátil. O destino atribui sequência/slot pelo procedimento seguro existente. Se usar registros internos em envelope, esclarecer como são validados e convertidos e nunca aceitar sequence externa como autoridade de gravação.

Preferir codec C++ compartilhado compilado para WASM a segunda implementação JS. Testar bytes de V1..V4 e FX com fixtures geradas pelo código real, inclusive quantização de V2. Capacidade/limites de overrides e combinação com rotas precisam ser checados por encode/decode real. CRC detecta corrupção acidental, não autentica conteúdo. Identidade de ROM não é apenas versão do firmware. Não prometer suporte a patch livre/custom, PCM, granular, aditivo ou layers quando não admitido pelo perfil. Recursos incompatíveis devem ser identificados antes de exportação; conversão com perda exige consentimento explícito e relatório.

## Semântica de importação

1. Ler arquivo com limites de tamanho, sem executar conteúdo; validar magic/versão/tipo, estrutura, campos obrigatórios, finitude, ranges, máscara, família, ROM, assets e capacidade.
2. Construir candidato isolado e comparar compatibilidade. Rejeitar versões desconhecidas/corrompidas e dependências ausentes sem mudar estado ativo.
3. Mostrar preview do que será importado, domínio, perdas e destino; nunca escrever dispositivo automaticamente. Aplicar atomicamente ou restaurar estado em falha.
4. Para armazenamento no P4, escolher slot explicitamente, executar transação firmware existente, confirmar resultado e ler novamente. Não modificar NVS diretamente pelo editor web.
5. Verificar equivalência semântica após decode e quantização; registrar diferenças conhecidas e toleradas, não normalizar silenciosamente.

Exportação local deve ser reimportável pelo Studio; exportação rotulada P4 exige prova de decode pelo mesmo contrato do firmware e teste de importação. Backup/restore completo é fluxo distinto, com manifest de dependências e pré-validação de todos os itens.

## Legado S3

Importar .s3p/JSON somente em fluxo legado explícito com validação. Mapear campos reconhecidos e indicar campos ignorados/não suportados; não transformar automaticamente em registro P4. Preservar o original e permitir cancelamento. Não tentar executar wire arbitrário recebido de arquivo importado sem validação de comandos admitidos. Bloquear gravação e comandos destrutivos por via legada quando dispositivo P4 ou desconhecido. .s3s/.s3b exigem contrato e testes próprios.

## Gate E2 / E6 / E9

- E2: prova de conceito nativa/WASM com fixture factory+overrides e codec existente, sem escrita física.
- E6: import/export round-trip para cada domínio admitido, golden bytes, validação de corrupções e compatibility, versão explícita, dependências e quantização.
- E9: transporte com handshake/profile, ACK/rejeição, timeout, read-back, teste de slot, reboot e preservação de registros anteriores; hardware pendente até ensaio real.

Ver [validação](STUDIO_VALIDATION.md) e [formato histórico](../../../smk-p4/docs/sound_editor_011_user_preset_format.md).
