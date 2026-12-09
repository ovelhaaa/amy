# G0 — Baseline de captura de áudio

## Versão de partida

Base escolhida: `origin/feature/smk-p4-harmonic-pads-019a1`, commit
`dd3e7b7ec023cce175e3b44b56231634a1642e2d`. O histórico remoto após fetch
mostra a sequência 0.18-D.1 → 0.19-A → 0.19-A.1 com builds P4, regressões em
host e qualificação física pendente no relatório da 0.19-A.1. O `origin/main`
em `836de3601e9c35064bf893237566fc9fcb298d45` integra SMK-S3 e não representa
essa linha. A branch do splash divergiu em 0.18-C.3 e tem evidência própria,
sem incorporar 0.18-D.1 ou os pads 0.19. G0 parte da linha mais recente
qualificada em software, sem juntar branches de UI. A última sessão física
documentada fica no guia 0.17B, com seu próprio firmware.

O pedido G0 define ESP32-P4/800 × 480. `specs.md` e `AGENTS.md` descrevem o
produto anterior S3/284 × 76. A mudança fica isolada em `smk-p4`.
[Relatório 0.19-A.1](../smk-p4/docs/harmonic_pads_019a1_ux_hardening_report.md) ·
[Guia físico 0.17B](../smk-p4/docs/performance_scenes_017b_bench_guide.md).

## Arquitetura auditada antes da mudança

| Parte | Baseline |
| --- | --- |
| Saída | No standalone, `standalone_main.cpp` inicia `amy_owner`. `Runtime::render()` usa AMY em `src/`. No perfil unificado, três blocos PCM pré-alocados separam render de `pcm_output08`. O sink `Pcm5102Output` escreve por DMA I²S. O display/link tem outro caminho de aplicação e não é alvo do G0. |
| PCM e I²S | 48 kHz, 256 frames, estéreo PCM16 intercalado, 1.024 B/bloco, prazo de 5,333 ms. TX simplex, mestre Philips, `I2S_NUM_AUTO`, quatro descritores × 256 frames, sem MCLK, timeout 20 ms. A saída física depende do perfil, com a bancada documentada usando GPIO50/51/52. Não há RX reservado no standalone. O IDF escolhe o controlador TX no boot. |
| Tarefas | Owner AMY prioridade 4 no perfil unificado (5 no legado), saída prioridade 6, USB prioridade 4, controle/LVGL em `app_main`. São tarefas sem afinidade explícita no aplicativo; o RTOS decide em qual núcleo executar. Render multicore interno do AMY está desativado no runtime P4. |
| Memória | PSRAM via malloc com configuração de boot hex a 200 MHz. A unidade histórica registrou 32 MiB. Pool LVGL 128 KiB em PSRAM, draw buffer 51.200 B e framebuffers reservados pelo port. AMY usa RAM interna para estruturas quentes e PSRAM para delays, samples e outras reservas. Os stacks/DMA críticos permanecem internos. |
| Medição de memória | 0.17B registrou 203.671 B livres aptos a DMA e 30.347.784 B livres em PSRAM em repouso em uma sessão anterior. São medições históricas; valores correntes em placa para 0.19-A.1 e G0 exigem novo ensaio. O firmware já reporta heap livre/mínimo/maior bloco por capacidade. |
| SD e codec | A placa prevê TF/SDMMC e ES8311. O standalone não monta SD/FAT e não tem driver ES8311, configuração de ADC ou saída onboard. NVS hospeda presets e estado. |
| FX | `fx_state.h`, o backend e a mailbox traduzem controles. EQ/chorus/echo/reverb são aplicados na cadeia interna do AMY (`src/amy.c`, `src/delay.c`). A fila PCM vê a saída já processada. |
| Presets e Lock | ROM/fábrica, editor e user presets no backend local. `user_presets.h` trata formatos versionados, `performance_lock.h` modela retenção de FX/Harmony/Arp/Macros, e Scenes seleciona domínios. Aplicação pelo owner, persistência NVS fora do render. |
| MIDI | `usb_midi_host` → `amy_runtime/usb_input.h` → perfil/bindings e mailbox → owner. O perfil legado e os resultados por banco estão no [plano G1](G1_ENGINE_ARCHITECTURE_PLAN.md). |
| Builds e testes | PlatformIO 6.1.18 no CI, plataforma pioarduino 55.03.36-1, ESP-IDF 5.5.2, LVGL 9.3.0. `.github/workflows/smk-p4-build.yml` cobre perfis P4/S3 e regressões. `run_harmonic_pads_019a1.ps1`, `run_host.ps1` e runners AMY/USB/SMK25/Harmony/Arp/FX cobrem caminhos complementares. |

Fontes locais: [PCM5102](../smk-p4/docs/pcm5102_wiring.md),
[memória 0.17B](../smk-p4/docs/performance_scenes_017b_memory_recovery.md)
e [workflow P4](../.github/workflows/smk-p4-build.yml).

## Referência de expansão

[Cópia integral v0.1](P4my_Diretrizes_Expansao_Granular_v0.1.md), obtida do
[commit 9fc4489](https://github.com/ovelhaaa/p4my/blob/9fc4489c46501a43582ba0bbb48da1bcc759a95f/docs/P4my_Diretrizes_Expansao_Granular_v0.1.md).
SHA-256 `2eee7cf1779b348be397e9a9e253a4c4f20393c85a0199ffee0d52957675ef5b`.

## Infraestrutura G0

`smk-p4/components/audio_capture` define um gravador PCM16 mono de 1–5 s,
separado de AMY/LVGL/storage. O worker que possuir a captura chama
`begin/start/service/stop/reset`, lê blocos só de uma tomada finalizada e
obtém a telemetria. O adapter IDF recebe o controlador RX explícito, o
controlador TX real e a configuração de slots/clock verificada. Usa quatro
descritores de 256 frames, estágio estéreo de 1.024 B e escolhe um slot para
gravação mono. Ao habilitar o adapter, manter o objeto de ISR em RAM interna.
Até 480.000 B de gravação saem exclusivamente da PSRAM, sem fallback.

A sessão termina e invalida a tomada após overrun, timeout ou erro de leitura.
O driver contabiliza um overrun por sessão interrompida. Nenhuma ligação
com o render, monitor do mic, DAC onboard ou SD é criada pelo build. Sem
vínculo verificado, o app reporta captura indisponível no serial e segue
com o instrumento. O perfil normal mantém o recurso compilado fora.
Consultar [qualificação física](G0_HARDWARE_VALIDATION.md) para os gates
de placa e [plano G1](G1_ENGINE_ARCHITECTURE_PLAN.md) para os contratos futuros.

## Validação executada

- **PASS** — `powershell -ExecutionPolicy Bypass -File smk-p4/tests/run_host.ps1`.
  Gravador e adapter RX simulados, 5 s/240.000 amostras e último bloco
  parcial, conversão dos dois slots, RMS/pico/DC/clipping, inicialização,
  falha de alocação, ausência de fonte, timeout, overrun, stop e reset.
  Inclui regressão de boot, display e TX, mais 34 testes Python.
- **PASS** — `pio run -d smk-p4 -e guition-editor-8 -j 8` na baseline e
  `pio run -d smk-p4 -e guition-editor-8-capture-g0 -j 12` no G0.
  O PlatformIO reportou 71.096 → 71.108 B de RAM estática (+12 B) e
  1.534.978 → 1.537.014 B de Flash (+2.036 B). O delta é do build em que
  RX continua sem vínculo. Heap, stack, DMA e render sob captura real
  exigem qualificação em hardware.
- **PASS** — Auditoria `check_blueprint_build.py` do perfil G0 e as 15
  entradas da [matriz de firmware](https://github.com/ovelhaaa/amy/actions/runs/47892661826),
  incluindo editor opt-in e bench opt-in, doze perfis de referência P4 e
  o S3 link. O job de host dessa primeira execução encontrou o caminho
  ausente de headers do AMY no runner legado de touch.
- **PASS** — `tests/run_smk_link.ps1` após incluir `src` no comando de
  compilação do teste touch. `run_usb.ps1`, `run_performance_014.ps1`,
  `run_smk25_0142.ps1`, `run_retrigger_probe.ps1` e `run_harmony.ps1`
  também passaram localmente.
- **PASS** — `run_arp_015.ps1 -Runtime -BaselineRoot <worktree-019a1>`
  depois de `run_harmony.ps1`. O PCM com Arp desligado coincidiu com
  a baseline, SHA-256
  `11fab98798fb56ec284f0723d115c829643ed0dc41e46fac926c023761fa6bf5`.
- **NOT RUN** — Placa, saída analógica, captura de voz e impacto no
  render sob uso físico. O SD ainda não está montado pelo standalone.
