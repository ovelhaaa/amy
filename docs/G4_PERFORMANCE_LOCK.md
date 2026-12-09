# G4 · Performance Lock

A política existente de Performance Lock continua disponível para o AMY. O recall granular seletivo depende da transação de preset descrita em [Presets e storage](G4_PRESETS_AND_STORAGE.md) e fica pendente nesta candidata.

O fluxo a validar primeiro deve manter a mesma fonte, a região e o Freeze de uma textura tocada, aplicando somente o caráter granular na fronteira de bloco. Uma troca de PCM bem-sucedida segue a limpeza já usada pelo Router. Um recall rejeitado deve conservar fonte, Hold e contexto anteriores. Harmony, Quantizer, Arp e BPM são propriedade do Runtime, e o novo recall deve chamar o contrato existente se precisar modificá-los.
