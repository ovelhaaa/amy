# P4my Studio — arquitetura alvo (E0)

Proposta, não implementação existente. Referência auditada: 2225c64. Manter os contratos atuais do P4my e preservar operação física durante evolução.

## Separação de responsabilidades

```text
UI (controles, biblioteca, performance)
  -> ações semânticas + estado canônico (snapshot/version)
  -> validação/capabilities + transação
  -> adaptador de runtime compartilhado
       native runner | WASM AudioWorklet | firmware P4
  <- resultado aplicado, revisão, telemetria e erros
  <-> codec portátil / librarian / transporte opcional
```

Preferir reutilizar C/C++ portátil já existente, extrair dependências específicas da plataforma somente quando necessário, mantendo uma única implementação semântica. Não presumir que amy_runtime.cpp inteiro seja compilável no browser: separar ownership, HAL, NVS, FreeRTOS, áudio e relógio. Inspecionar dependências antes de decidir extração E2; preservar API e testes existentes.

## Estado

- Patch: identidade da família, referência factory ou outro tipo explicitamente admitido, overrides esparsos, valores originais/efetivos, macros e rotas conforme perfil.
- FX: configuração separada e vínculo explícito com patch/scene conforme firmware.
- Performance: tempo, harmony, arp, patterns, scenes, lock, configuração MIDI; preservar contexto de acordo com domínio.
- Assets: PCM/granular referenciados por identidade, hash e metadados; não gravar WAV inteiro dentro de registro NVS.
- Device/session: conexão, capabilities, slot, revisão, seleção UI, histórico e estado transitório; não exportar tudo como se fosse timbre.

Ações semânticas versionadas, validação antes de efeito, reset e recall determinísticos. Uma revisão desejada e uma aplicada, com pending/error; updates de UI não devem reenviar comandos por acidente. Um único owner da mutação do motor; eventos ordenados, bounded queue, coalescing de parâmetros (não de note-off/panic), atualização no limite de bloco quando necessário. Undo/redo em snapshots semânticos ou deltas reversíveis; não usar endereços físicos de osciladores em presets.

## Adaptador Web

Manter integração WASM real; o JS atual usa API upstream em docs/amy.js. E1 estabiliza a bridge sem reimplementar DSP. E2 avaliar runner C/C++ que reutilize adapter de materialização, lógica de edição e FX, compilado native e WASM com mesmas opções relevantes. Expor API tipada mínima de lifecycle, capabilities, load/apply/read-back, MIDI/eventos, render, métricas, codec; assinaturas concretas dependem do spike. Nenhuma alteração em docs/amy.js gerado manualmente.

Perfil de referência P4: 48 kHz, bloco de 256 frames, polifonia efetiva conforme build (4/6/8), ROM e capacidades reais. AudioWorklet costuma solicitar 128 frames; adaptar por FIFO sem descartar frames, preservar continuidade, medir underruns. AudioContext pode negociar taxa distinta; caso necessário reamostrar explicitamente e reportar taxa real e latência; comparação offline na taxa nativa. Não falsificar valores de métricas. Offline render separado de playback; seed explícita onde houver aleatoriedade e clock de amostras.

Sem heap/locks/I/O inesperados no caminho de áudio; buffers e filas pré-alocados onde necessário. Transições, clipping, headroom, ownership e sustain devem seguir P4. Falhas de trabalho não deixam notas presas.

## Fonte de parâmetros e publicação

Referências:
- [sound_edit.h](../../../smk-p4/components/amy_runtime/sound_edit.h) — IDs, domínios, state e mailbox.
- [sound_edit_runtime.inc](../../../smk-p4/components/amy_runtime/sound_edit_runtime.inc) — aplicação efetiva.
- [fm_topology.h](../../../smk-p4/components/amy_runtime/fm_topology.h) e [juno_components.h](../../../smk-p4/components/amy_runtime/juno_components.h).
- [fx_state.h](../../../smk-p4/components/amy_runtime/fx_state.h), [runtime_config.h](../../../smk-p4/components/amy_runtime/runtime_config.h), [performance_scene.h](../../../smk-p4/components/amy_runtime/performance_scene.h).
- [Granular Lab](../../../labs/granular) — runner e testes native/WASM, não fundir engines antes de definir contratos.

Gerar manifesto de build com revisão AMY, ROM hash, schema/capabilities, build profile, sample rate, block size e polifonia. Interface consulta capabilities reais e mostra indisponíveis com motivo. Catálogo e metadados gerados a partir das fontes P4 qualificadas; modo AMY genérico explicitamente separado.

Código-fonte web em tools/amy-studio. GitHub Pages sincroniza para docs/studio, usando workflow existente. E1 adiciona testes ao PR e checagem funcional; não editar cópias em paralelo. Cache/versionamento dos assets precisa garantir que JS e WASM sejam do mesmo build.

## Transferência e segurança

Primeiro biblioteca local e codec; depois transporte com handshake e confirmação. Dispositivo desconectado não é erro do editor local. Conexão por perfil detectado, sem fallback silencioso para comandos S3. Enviar snapshot validado, escolher slot explicitamente, verificar ACK, read-back e commit do dispositivo; timeout/rejeição não significa sucesso. Nunca sobrescrever slot sem decisão explícita. Leitura/backup precedem restore. Não exponha comandos de escrita sem contrato testado. Ver [contrato](STUDIO_PRESET_CONTRACT.md).
