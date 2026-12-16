# Cobertura dos parâmetros do P4my

A matriz agrupa IDs homogêneos. O manifesto do WASM enumera cada descritor e o snapshot exportado pelo Live Lab mostra a disponibilidade real do patch. As colunas Studio e V2 se referem, respectivamente, ao backend web legado e ao codec binário do firmware.

| Parâmetro | IDs | Runtime e Sound Editor P4 | ABI/WASM e Live Lab E2.4 | Studio legado | V2 |
| --- | --- | --- | --- | --- | --- |
| Juno cutoff, ressonância, envelope de filtro e key tracking | 0–1, 19–20 | Editáveis com filtro compatível | Editáveis com readback. Fixture PCM cobre cutoff e testa ressonância | Cutoff e ressonância via wire, com contrato próprio | Máscara de patch |
| Juno ataque, release, decay e sustain | 2–3, 17–18 | Editáveis conforme envelope capturado | Editáveis com readback e política de envelope | ADSR próprio traduzido para wire | Máscara de patch |
| Juno main, sub, noise e pan | 21–23, 27 | Editáveis conforme componentes capturados | Editáveis com readback | Mixer e osciladores têm domínios próprios | Máscara de patch |
| Juno pulse width, detune e velocity | 24–25, 28 | Editáveis conforme componentes e patch | Editáveis com readback | PWM e detune do editor legado usam seu tradutor | Máscara de patch |
| FM nível e ratio de operadores 1–6 | 4–15 | Editáveis conforme topologia e domínio capturado | Editáveis com readback. Fixtures cobrem operadores distintos e extremos | Seis operadores com wire e endereçamento próprios | Máscara de patch |
| FM profundidade, feedback e algoritmo | 16, 29, 57 | Editáveis. Algoritmo remapeia o caminho de operadores | Editáveis com readback. Algoritmo sem automação contínua | Algoritmo e operadores no editor/SysEx legado | Máscara de patch |
| FM ataque, decay e velocity de operadores 1–6 | 30–47 | Editáveis por operador quando suportados | Editáveis com readback. Curvas EG completas seguem fora do contrato | Envelopes e importação DX7 no backend legado | Máscara de patch, tempos densos quantizados |
| Nível do patch | 26 | Escala o nível por instrumento | Editável com readback | Volume/níveis via wire | Máscara de patch |
| LFO taxa, profundidade, onda e destino | 48–51 | Editáveis com LFO admitido. Cutoff requer filtro Juno | Editáveis com readback e opções efetivas | Controles próprios, sem paridade confirmada | Máscara de patch |
| Modulação liga/desliga, fonte, destino, quantidade e polaridade | 52–56 | Rota implementada. Fonte off/mod wheel. Destinos off, vibrato e cutoff onde aplicável | Editáveis com readback. Rotas adicionais indisponíveis | Matriz própria do Studio | Máscara de patch |
| Delay tempo livre, feedback e mix | 64–66 | FX de sessão e monitoramento do tempo DSP | Editáveis com readback; fixture PCM de FX | Delay legado com valores próprios | Configuração FX separada |
| Chorus, reverb, master tone, EQ, bypass e delay sync/divisão | — | Implementados no subsistema FX, conforme `FxConfig` | Fora do contrato v1. Chorus e reverb permanecem no runtime | Parte dos efeitos via wire | Configuração FX separada |
| Master, bend, mod wheel, sustain, Panic e notas | — | Runtime e comandos de performance | Bend, CC1, pedal e notas são comandos. Estado de pedal, notas e geração é somente leitura na ABI | MIDI, teclado e controles próprios | Fora dos overrides V2 |
| Macros de performance, páginas de cena, harmonia | — | Implementados pelo firmware e capturados em contratos próprios | Sem edição na ABI E2.4 | Estruturas legadas próprias | Extensão do firmware e cenas, conforme versão |
| Outros osciladores, resíntese, envelopes completos DX7, LFO2 e matriz arbitrária | — | Existem no AMY ou no backend legado conforme o recurso | Incompatíveis com o editor materializado atual ou ainda sem adaptação no perfil | Cobertura varia por editor | Fora da máscara V2 do P4 |

A cobertura de escrita acima significa que o contrato usa os destinos e a disponibilidade do runtime, e oferece confirmação e leitura de volta. A qualificação PCM verifica alterações representativas e os testes do Sound Editor Native. Ela não certifica isoladamente a resposta sonora de cada combinação de parâmetros, patch e fase da nota. O firmware ainda tem rótulos e controles próprios de apresentação em `ui_parameters.cpp`. A família, domínio e permissões do motor vêm do registro em `sound_edit.h`.
