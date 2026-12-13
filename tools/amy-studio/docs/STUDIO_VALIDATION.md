# P4my Studio — plano de validação (E0)

Proposta de testes, não resultados. Baseline 2225c64 inspecionada estaticamente. Não foram executados build, testes de áudio ou navegador/placa nesta E0.

## Pirâmide de evidências

| Nível | Evidência | Gate |
| --- | --- | --- |
| Estado JS | testes unitários com fake bridge | transações, restore, undo/redo, rejeição e comandos determinísticos |
| Codec C++ | fixtures e testes native/WASM | bytes e decode compatíveis, CRC e ROM, quantização, rejeição segura |
| Runtime native/WASM | render offline com eventos iguais | equivalência de estado e áudio por família/perfil |
| Browser real | smoke com áudio desbloqueado | áudio medido, não simulado; worklet sem falhas no cenário |
| Hardware | PCM digital ou captura documentada, serial/log, reboot | correspondência real e gravação confirmada |
| Musical | SMK25, timbres e sequências representativos | avaliação do usuário com volumes comparáveis |

Passar teste de existência de arquivo ou HTTP 200 não comprova som. Fake bridge comprova comportamento JS, não implementação do motor.

## E1 — testes obrigatórios

| ID | Cenário | Evidência esperada |
| --- | --- | --- |
| S01 | factory sem overrides | apenas base e estado explicitamente aplicável; sem defaults invasivos |
| S02 | factory + cutoff/envelope/FX editados | restore após load/import/undo/redo preserva ordem semântica e valores |
| S03 | custom e legado wire | discriminação explícita; sem early return errado; wire não validável rejeitado |
| S04 | zero e enums | zero válido preservado; NaN, inválido, tipo errado rejeitados sem mutação |
| S05 | drag, macro, FX, history | um undo por gesto; redo limpo após nova edição |
| S06 | export/import local | snapshot idêntico ou diferenças explicitamente rejeitadas/reportadas |
| S07 | import corrompido/versão errada | estado e histórico intactos; erro visível |
| S08 | startup concorrente, timeout e retry | single-flight; sem playing falso; ordem e política de notas explícitas |
| S09 | bridge sem analisador/motor | métricas indisponíveis, sem dados inventados nem sucesso falso |
| S10 | WebSerial ausente/rejeição | nenhum sucesso de gravação sem confirmação; sem escrita P4 por legado |
| S11 | UI-state | mudança na interface atualiza snapshot; restore atualiza interface sem loops |
| S12 | browser smoke | se executável: carregamento WASM, nota com sinal real, note-off/panic e console limpo; caso contrário pendência explícita |

Adicionar testes antes das correções. Relatar comando, versão de ambiente, resultado, logs/artefatos e limitações. CI deve executar regressões do Studio em mudanças do frontend, não só granular; manter cobertura preexistente. Não ocultar falhas com retries ilimitados.

## E2+ — equivalência de áudio

Mesma revisão, ROM/capabilities, perfil, taxa, seed (se aplicável), estado inicial, sample clock e eventos em frames. Usar 48 kHz/256 como referência P4, verificar perfil e opções do build; se AudioContext for diferente, comparar offline antes de resampling e validar separadamente saída real. Alinhar latência somente por regra documentada; não normalizar ganho ou cortar caudas para mascarar diferenças.

Cenários iniciais: timbre Juno sustentado e staccato; cada família FM com algoritmos representativos e depois todos admitidos; ataques/releases extremos; 1/4/6/8 vozes quando suportado; velocity, bend, sustain/panic, voice steal; override em notas ativas; chorus/delay/reverb/EQ isolados e combinados; tempo/sync e troca de patch com lock; posteriormente PCM/granular, arp e performance.

Medir PCM por canal: pico, RMS, DC, erro máximo e RMS de diferença, pitch, espectro/harmônicos, tempos de envelope e caudas, clipping, continuidade e eventos perdidos. Comparar estados/checkpoints e decisões discretas (admissão, ownership, notas, eventos e parâmetros efetivos) exatamente onde determinísticos. Tolerâncias de áudio a estabelecer em E2 com baseline e justificativa por tipo de teste; não copiar tolerâncias granular sem medir AMY. Fixar thresholds antes de qualificar novas mudanças; reportar pior caso, não apenas médias.

Referência metodológica: [G3 Native/WASM](../../../docs/G3_NATIVE_WASM_EQUIVALENCE.md) e [labs/granular](../../../labs/granular). Aproveitar padrões de render determinístico, manifest, fixtures e worklet tests; não alegar equivalência Studio por associação.

## Presets / hardware

Golden records V1..V4 e FX conforme fontes C++; casos de máscara, ROM, nomes, limites de bytes e quantização. Malformado/truncado/CRC errado/versão futura/asset ausente deve falhar fechado. Read-back e reboot; verificar slot escolhido, preservação de outra cópia e rejeição de comandos atrasados. Para USB/WebSerial: desconexão, erro, timeout, retry com idempotência e cancelamento. Testar restauração de backup somente em ambiente seguro ou slots reservados.

Registrar hardware, firmware commit/profile, interface de áudio, níveis e método de captura, sample rate, scripts, data e observações; separar PCM digital de DAC/ADC analógico. Não exigir igualdade bit a bit entre capturas analógicas.

## Definition of done por controle

Capacidade real identificada; unidade/default/intervalo validados; efeito aplicado ao alvo correto (todas as vozes quando aplicável); estado desejado/aplicado observável; restauração e persistência testadas conforme domínio; comportamento de erro definido; equivalência de áudio e firmware quando o controle é rotulado P4; documentação e testes de regressão. Se só houver UI, marcar indisponível/experimental.
