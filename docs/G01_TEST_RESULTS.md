# G0.1 — Resultados e orçamento

## Base e método

A PR #49 está em revisão sobre `feature/smk-p4-harmonic-pads-019a1`.
A série G0.1 parte de `5153032c` e usa `dd3e7b7e` como referência original.
O splash divergente continua em sua própria branch. As verificações de
software usam PlatformIO 6.1.18, pioarduino 55.03.36-1, IDF 5.5.2 e
LVGL 9.3.0, sem upload. A qualificação física está no
[roteiro de bancada](G01_HARDWARE_QUALIFICATION.md).

## Testes

| Status | Comando ou verificação | Evidência |
| --- | --- | --- |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-capture-g01 -e guition-editor-8-bench -j 8` | Ambos os perfis geraram firmware. |
| PASS | `python smk-p4/tests/check_blueprint_build.py` com flags do perfil de bancada e cada ambiente | Gate, fontes, símbolos de diagnóstico, pool LVGL e AMY a 48 kHz/256 confirmados nas duas imagens. |
| PASS | `./smk-p4/tests/run_host.ps1` | G0 lifecycle e RX simulado, máquina de estados G0.1, recusa de memória, início manual e por limiar, cancelamento, geração, tamanho interrompido, gravação parcial simulada e nomes exclusivos. Python `wave` conferiu 64 amostras PCM bit a bit, RIFF, fmt, data, 48 kHz, byte rate, alinhamento e duração. 34 testes Python de regressão passaram. |
| PASS | `run_amy.ps1 -Voices 4`, `-Voices 6`, `-Voices 8` | Inicialização, notas, mix, Panic, releases e fluxo de comandos reais na bancada host. |
| FAIL herdado | `run_amy.ps1 -Voices 8 -SoundLibrary` | `polyphony_test.cpp:82`, `kLibraryEngineHeapBudgetBytes`. Reproduzido na G0 no mesmo ambiente. |
| PASS | `run_usb.ps1`, `tests/run_smk_link.ps1`, `run_smk25_0142.ps1`, `run_harmony.ps1`, `run_performance_lock_0152a.ps1` | Suítes host de USB, touch/link, perfil SMK25, Harmony e Performance Lock. |
| PASS | `run_arp_015.ps1 -Runtime -BaselineRoot <worktree-dd3e7b7e>` | PCM com Arp desligado idêntico à referência. SHA-256 `11FAB98798FB56EC284F0723D115C829643ED0DC41E46FAC926C023761FA6BF5`. |
| PASS | `run_step_sequencer_016a.ps1`, `run_step_sequencer_midi_016c.ps1` e `run_step_sequencer_ui_016b.ps1` | Sequenciador, entrada MIDI, navegação, Panic e ciclos LVGL em host. |
| PASS | `generate_factory_library.py --check` e `run_factory_runtime.ps1` | Catálogo e 687 swaps em runtime, com oito vozes, falhas e recuperação. O runner antigo requer `CPLUS_INCLUDE_PATH` apontando para `smk-p4/tests/nvs_mocks`, ausente do comando padrão. |
| PASS | `run_fx_tests.ps1 all` e repetição dos gates individuais a partir de `gate_g_ui` | 19 verificações passaram. A primeira execução parou na falta do archive LVGL host. Após sua geração pelo preview, G e os testes seguintes passaram com os mesmos critérios. |
| PASS | `run_harmonic_pads_019a1.ps1 -Regressions` | Pads/owner/HOLD, estabilidade LVGL, cenas, padrões, navegação, Harmony e regressões do editor com AMY real. |
| FAIL herdado | `smk-p4/ui-preview/run_preview.ps1` | Navegação para Scenes, `blueprint_test_suite.cpp:378`, reproduzida na G0. |
| FAIL herdado | `run_factory_ui.ps1` | Busca do botão, `factory_ui_test.cpp:52`, com falha de alocação de synth na saída precedente. Também ocorre na execução preservada da G0. |
| FAIL herdado | `run_sound_editor.ps1` | Geometria FM, `fm_algorithm_selector_test.cpp:360`. Reproduzido na G0. |

Os testes de falha de escrita e ausência de destino são de host. A
enumeração ES8311, ausência/remoção do cartão físico, recuperação
elétrica e os tempos reais permanecem **NOT RUN**.

## Recursos

| Imagem de bancada | Flash, tamanho de firmware.bin | RAM estática, seções DRAM de dados e BSS |
| --- | ---: | ---: |
| Original | 1.641.136 B | 71.644 B |
| G0 | 1.643.136 B | 71.644 B |
| G0.1 desabilitado | 1.641.104 B | 71.652 B |
| G0.1 habilitado | 1.752.192 B | 74.640 B |

Os dois primeiros valores vêm dos artefatos de bancada preservados nos
worktrees da baseline. Os dois últimos vêm dos builds executados nesta
etapa. RAM estática soma `.dram0.data`, `.dram1.data`, `.dram0.bss` e
`.dram1.bss` de `riscv32-esp-elf-size -A`. O maior aumento de flash
engloba FAT/SDMMC e o codec. Heap dinâmico e stack ficam fora dessa soma.
A G0.1 habilitada acrescenta 111.088 B na imagem e 2.988 B de DRAM estática
sobre a G0.1 desabilitada. SHA-256 do binário opt-in gerado
`8F323897341071A73CFF0B30D4AAFFD43955D39E62FFD08660141A6EBC5999D3`.

O custo estático de RX é um estágio estéreo de 1.024 B mais a flag por
controlador. O IDF reserva 4 × 256 × 2 × 2 = 4.096 B de payload DMA,
além dos descritores, filas e controle do driver. O stack reservado do
worker é 6.144 B. A fila tem oito comandos e o status usa um mailbox
unitário. Os buffers da gravação de 1, 2 e 5 s têm 96.000, 192.000 e
480.000 B. Quando habilitados e admitidos, 10 e 30 s usam 960.000 e
2.880.000 B. O writer de WAV usa dois arrays de 512 B na sua pilha.
Há espaço adicional para FAT, SDMMC, paths e alocações do codec/RTOS.
As quantidades acima são configuração ou cálculo, não uso medido de
heap/stack.

O monitor existente reporta heap interno, maior bloco, heap DMA, PSRAM,
stack de controle/áudio/saída, render máximo/médio, contadores de prazo
e risco de refill. A G0.1 expõe o menor stack livre do worker, bytes da
tomada, overruns/timeouts, tempo máximo de bloco RX e erros de storage.

| Cenário | Heap interno/máximo contíguo, DMA, PSRAM e stack | Render médio/máximo, refill e prazos | RX/SD |
| --- | --- | --- | --- |
| Original (`dd3e7b7e`) | NOT RUN | NOT RUN | Sem captura e SD |
| G0 (`5153032c`) | NOT RUN | NOT RUN | Diagnóstico RX não vinculado |
| G0.1 desabilitado | NOT RUN | NOT RUN | Gate físico desligado |
| G0.1 em espera | NOT RUN | NOT RUN | Vínculo e clocks pendentes da bancada |
| G0.1 gravando | NOT RUN | NOT RUN | Overruns e níveis a medir |
| G0.1 exportando | NOT RUN | NOT RUN | Tempo de SD e impacto no TX a medir |

## Parecer

**CONDITIONAL GO.** O candidato permite avançar à qualificação de bancada. O primeiro WAV
físico, a inspeção dos clocks/slot e a comparação de refill e deadlines
do PCM5102 sob captura/exportação são os gates para uso musical. A audição
diagnóstica pelo PCM5102 fica na G1.
