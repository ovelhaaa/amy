# G4 · Presets e storage

O laboratório continua lendo o schema `p4my-grain-preset` v2 e as migrações de v1. No firmware, a persistência de presets granulares e o importador do laboratório ficam pendentes. AMY e PCM conservam seus formatos atuais.

A próxima revisão precisa separar metadados do timbre, referência da fonte e valores do DSP. A validação de schema, valores finitos, limites, checksum e resolução da fonte deve ocorrer no worker. Um recall que exige outra fonte precisa manter amostra e parâmetros anteriores até a confirmação de uma única transação em fronteira de bloco. Referências de gravações residentes não devem sobreviver ao boot sem exportação bem-sucedida para WAV. O teste de migração deve comparar fontes iguais, parâmetros importados e hashes de PCM Native/WASM antes da audição física.
