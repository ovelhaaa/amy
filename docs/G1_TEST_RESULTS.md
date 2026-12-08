# G1 — Resultados de software e orçamento

A base é G0.1 `19c3f668` e a G0 (#49) continua como dependência.
Ferramentas desta execução: PlatformIO 6.1.18, pioarduino 55.03.36-1,
ESP-IDF 5.5.2, LVGL 9.3.0 e GCC host. A unidade de áudio é 48 kHz,
256 frames, com prazo nominal de 5,333 ms.

| Status | Verificação | Evidência |
| --- | --- | --- |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-sample-g1 -j 8`, `pio run -d smk-p4 -e guition-editor-8-bench-capture-g01 -j 8` e `check_blueprint_build.py` | Gate G1 e painel presentes apenas no perfil opt-in, áudio e configuração PCM conferidos nos dois. |
| PASS | `run_g1.ps1` e `run_g1.ps1 -Sanitize` | WAV, taxas, movimento reverso, razões cromáticas, interpolação, uma voz, pan, velocity, release, one-shot, retenção, fila cheia, pickup e 500 publicações concorrentes. UBSan em modo trap, sem biblioteca externa. |
| PASS | `run_g1_runtime.ps1 -BaselineRoot <worktree-G0.1>` | Trocas reais AMY/PCM, Arp e Harmonic Pad durante troca, sustain, Panic, geração USB, referências e proteção de malloc/free no hot path. A G1 ligada e desligada em AMY produziu o mesmo PCM da G0.1, SHA-256 `11FAB98798FB56EC284F0723D115C829643ED0DC41E46FAC926C023761FA6BF5`. |
| PASS | `run_g1_panel.ps1` | LVGL host, abertura e fechamento, botões indisponíveis sem sample, revisão de catálogo, Play e Stop. |
| PASS | `run_host.ps1` | Captura, RX simulado, exportação da G0.1, PCM e 34 testes Python. |
| PASS | `run_usb.ps1`, `run_smk25_0142.ps1`, `tests/run_smk_link.ps1`, `run_harmony.ps1 -ReuseObjects`, `run_performance_lock_0152a.ps1` | Regressões de comunicação e performance. Os objetos C do AMY vieram da mesma baseline e foram relinkados com o Runtime G1. |
| PASS | `run_step_sequencer_016a.ps1`, `run_step_sequencer_midi_016c.ps1`, `run_step_sequencer_ui_016b.ps1`, `run_arp_015.ps1 -Runtime -BaselineRoot <worktree-G0.1>` | Regressões música/USB e determinismo PCM do Arp. |
| PASS | `run_fx_tests.ps1 all` | 19 verificações, incluindo Delay sincronizado, Chorus, EQ, Reverb e persistência. |
| PASS | `run_sound_editor.ps1` e repetição `-FmOnly` | Asserções exatas de geometria atualizadas para o layout responsivo e os quatro vértices do bus de saída. Edição, Compare e Revert e teste de 32 algoritmos passaram. |
| PASS | `run_factory_ui.ps1`, relink final dos objetos LVGL | O teste passou após migrar para o seletor de categorias, pré-seleção e Carregar Já reais. O OOM injetado no ensaio permanece coberto. |
| PASS | `run_harmonic_pads_019a1.ps1 -Regressions` | Execução completa com manifesto PASS em checkout fixo de `5a107bdb`. Pads, Harmony, navegação/ritmo e seis suítes LVGL complementares. |
| PASS | `run_factory_runtime.ps1` | Catálogo e 687 swaps de patch no AMY existente. Runner usa os mocks NVS e cria seu diretório de saída. |
| PASS | `run_amy.ps1 -Voices 4`, `-Voices 6` e `-Voices 8` | Runtime AMY nas capacidades existentes. |
| FAIL herdado | `run_amy.ps1 -Voices 8 -SoundLibrary` | `polyphony_test.cpp:82`; a mesma asserção de heap falhou na G0.1. O limite e a asserção continuam vigentes. |
| FAIL herdado | `smk-p4/ui-preview/run_preview.ps1` | A navegação agora valida Patterns, Scenes e Diagnostics em ordem. A suíte legada continua parando na expectativa de `ENCADEAR [PLAN]`, botão ausente na implementação de Performance da G0.1. |
| NOT RUN | Bancada com G0.1, G1 AMY, G1 PCM, troca e importação SD | Sem execução física, flash ou qualificação elétrica nesta entrega. |

## Orçamento

| Imagem física candidata | Flash (firmware.bin) | DRAM estática (.dram0/.dram1 data+bss) |
| --- | ---: | ---: |
| G0.1 bench com captura preservada | 1.752.192 B | 74.640 B |
| G1 desligada, com captura G0.1 | 1.752.208 B | 74.640 B |
| G1 opt-in | 1.765.824 B | 85.600 B |

O build ativo acrescenta 13.616 B ao binário e 10.960 B de DRAM
estática em relação ao build G1 desligado. SHA-256 do binário opt-in:
`28733182E02A1DFAE3404A9DC3A394A0E0B2F4B1253B7C5026C1EB1319BFA73A`.
O custo inclui painel/catálogo, snapshots do worker, slots de publicação
e bloco PCM estático. O Audio Owner e o Output mantêm as prioridades
originais. A admissão do worker permite um teto de importação de 2,88 MB e reserva
de 4 MiB de PSRAM por admissão. A waveform simplificada ficou fora da G1.

O benchmark host do núcleo PCM, 10.000 blocos de 256 frames, observou
aproximadamente 10 µs por bloco em média e pico de 1,51 ms em tempo de
parede, incluindo escalonamento do Windows. O resultado não mede o
ESP32-P4. O custo do roteador depende da carga dos eventos e da
transição. As rampas processam até 128 frames por bloco e o hot path
permanece sem alocação, com confirmação no teste do Runtime.

| Estado em placa | Tempo, heap interno/DMA/PSRAM e stack |
| --- | --- |
| Baseline G0.1 com AMY | NOT RUN |
| G1 desligada | NOT RUN |
| G1 com AMY | NOT RUN |
| G1 com PCM | NOT RUN |
| G1 durante troca | NOT RUN |
| G1 durante importação | NOT RUN |

**CONDITIONAL GO para bancada.** Validar a primeira audição, o SD,
a revisão física e as margens de áudio com o
[roteiro de qualificação](G1_HARDWARE_QUALIFICATION.md).
