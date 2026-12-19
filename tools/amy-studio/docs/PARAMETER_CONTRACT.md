# P4my Parameter Contract v1

O registro do editor vive em [parameter_contract.inc](../../../smk-p4/components/amy_runtime/parameter_contract.inc). O firmware e os runtimes Native/WASM compilam as mesmas linhas para definir IDs, família e validação. O adaptador [api.cpp](../../../labs/p4my-runtime/api.cpp) acrescenta três controles de delay, com limites e defaults da configuração de FX compartilhada. O estágio Pages extrai os descritores do WASM real e publica o mesmo catálogo que o Worker consulta. O Inspector usa esses metadados para construir os controles.

| IDs | Escopo | Compatibilidade |
| --- | --- | --- |
| 0–57 | Overrides do patch | IDs do Sound Editor e codec V2. Cutoff 0, nível OP2 5 e ratio OP2 11 mantêm a ABI anterior. |
| 58–63 | Reservados | Fora do registro atual. |
| 64–66 | Delay da sessão | Tempo livre, feedback e mix. Fora da máscara persistida no V2. |

## Descoberta e leitura

- `p4my_parameter_version`, `p4my_parameter_count`, `p4my_parameter_id` e `p4my_parameter_descriptor` operam antes de iniciar instância. A enumeração usa índices e retorna IDs estáveis, que podem ser esparsos. O descritor é JSON UTF-8 copiado para o buffer do chamador.
- `profile.parameterCount` (`58`) informa exclusivamente a quantidade de overrides persistíveis do patch (IDs `0–57`, cobertos pela máscara do codec V2). Os três controles de delay da sessão (IDs `64–66`) têm `scope: "session"`, ficam fora do V2 e fora de `patches[].parameters`. O contrato completo soma `61` descritores (`parameterContract.totalCount === 61`, `patchParameterCount === 58`, `sessionParameterCount === 3`).
- `manifest.patches[].parameters` (gerado no staging WASM a partir de todos os `58` IDs de patch via `p4my_patch_editable`, sem lista fixa `[0, 5, 11]`) é uma prévia preliminar de catálogo. A disponibilidade definitiva sempre vem de `p4my_parameter_state` após a materialização do patch e pode mudar ao trocar de patch ou topologia FM (`fm.algorithm`, ID `57`). A máscara de opções na leitura é mais restrita quando o patch carece de filtro editável.
- O carregamento no navegador (`loadAssets` / Worker `init`) valida versão da ABI (`1`), versão do Parameter Contract (`1`), contagens `58 + 3 = 61`, `revision`, `sourceSha256`, `romSha256` e `wasmSha256` entre manifesto, JavaScript e binário WASM.
- O layout de `P4myParameterState` tem cinco palavras de 32 bits, dois campos inteiros e três IEEE-754. `P4MY_UNAVAILABLE` indica um parâmetro conhecido indisponível. IDs desconhecidos e valores fora do domínio retornam `P4MY_ARGUMENT`. O estado de erro deixa o buffer de leitura sem alterações. O estado da nota, clipping e OOM continuam acessíveis pela ABI anterior.
- As revisões de patch, editor e FX são lidas por `p4my_state`. A revisão do patch avança na captura. A revisão do editor acompanha o serviço de edição e pode avançar se uma validação interna posterior recusar o pedido. A confirmação usa o status do comando junto com o novo readback.
- `p4my_clear_override` restaura um campo. `p4my_clear_overrides` limpa a máscara manual do patch atual. O delay tem restauração individual para os defaults da sessão.

| Valor | Fonte |
| --- | --- |
| Default | Metadado do registro. Os parâmetros de patch têm default `null` porque a origem vem da ROM. |
| Original | Captura do patch antes de editar. Para delay, o campo contém o padrão da sessão. |
| Solicitado | Última intenção do frontend para aquele ID. Pode estar pendente, descartada ou recusada. |
| Manual | Valor de override aceito pelo editor ou configuração solicitada de FX. |
| Aplicado | Valor publicado pelo editor após composição, ou tempo DSP real do delay. Para patch, representa o parâmetro do editor antes das modulações de áudio. |
| Override | Bit da máscara manual para patch, diferença em relação à configuração padrão para delay. |

## Aplicação e persistência

O mesmo proprietário chama ABI de edição e DSP entre blocos de 256 frames. A ABI verifica domínio finito, tipo e disponibilidade antes de usar os mailboxes de editor ou FX. O Worker rejeita gerações antigas e só o resultado com a sequência correspondente resolve o pedido visual. O Worker publica novos snapshots quando patch, editor, FX ou tempo DSP mudam. O AudioWorklet continua lendo apenas PCM.

A política `block` indica aplicação na fronteira do bloco. `envelope` atualiza os alvos ou tempos do envelope e a resposta depende de sua fase. A velocity controla a resposta a notas, indicada por `note`. `topology` reconfigura o roteamento FM no runtime existente e fica fora da automação contínua. `delay` publica o tempo efetivo em amostras inteiras. A resolução zero indica domínio contínuo do editor. Ataque, decay e release Juno usam milissegundos inteiros. A interface usa escala logarítmica para cutoff e taxa de LFO, com edição numérica exata.

`p4my_save_overrides_v2` e `p4my_restore_overrides_v2` usam o codec existente de 160 bytes no patch factory correspondente. A gravação falha quando a combinação excede a capacidade V2. Aplicam-se o CRC, a identidade ROM, a compatibilidade de família e a quantização densa originais. FX, macros de performance ampliadas e rotas customizadas usam seus contratos próprios.

## Evolução

Trate os IDs numérico e textual como persistentes. Reserve IDs aposentados, acrescente novos sem renumerar os anteriores e mantenha o mesmo significado físico para os IDs publicados. Traduções usam o identificador textual como chave. A compilação verifica colisões dos IDs do editor, e a qualificação valida também o manifesto combinado. Adições compatíveis preservam a versão 1. Mudanças incompatíveis de tipo, domínio, representação ou layout exigem versão explícita e caminho de migração. Consumidores podem ignorar novos campos e IDs desconhecidos.
