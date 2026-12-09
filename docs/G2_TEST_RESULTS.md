# G2 · Validação e resultados

Referência G1 `ddc61495`. Os comandos abaixo são executados da raiz do repositório. Os testes de host usam 48 kHz e 256 frames. Qualificação elétrica, audição na Guition e prazo de 5,333 ms permanecem para a bancada.

## Validação em software

Os scripts abaixo ficam em `smk-p4/tests/`.

| Status | Comandos | Cobertura |
| --- | --- | --- |
| PASS | `run_g1.ps1 -Sanitize`, `run_g2.ps1`, `run_g2.ps1 -Sanitize` | WAV, retenção e publicação concorrente, 1/4/8 vozes, ADSR, reverse, ping-pong, crossfade, SK, waveform, pickup e UBSan. |
| PASS | `run_g1_runtime.ps1 -G2 -BaselineRoot <G1>`, `run_g1_runtime.ps1 -BaselineRoot <G0.1>` | Audio Owner real, trocas AMY/PCM, acordes, fonte, bend, sustain, Arp, Harmonic Pads, Panic, proteção de heap e igualdade PCM do AMY. |
| PASS | `run_g1_runtime.ps1 -G2 -SharedFx` | Audio Owner com FX, entrada estéreo, EQ, Chorus, Delay, Reverb, caudas e reinicialização. |
| PASS | `run_g1_panel.ps1 -G2` e `./smk-p4/ui-preview/run_preview.ps1` | LVGL 9.3, catálogo, controles, render da waveform, rejeição de geração obsoleta, navegação e 23 capturas do preview. |
| PASS | `run_host.ps1`, `run_usb.ps1`, `run_smk25_0142.ps1`, `run_performance_lock_0152a.ps1`, `run_step_sequencer_016a.ps1`, `run_step_sequencer_midi_016c.ps1`, `run_factory_runtime.ps1`, `run_sound_editor.ps1`, `run_amy.ps1 -Voices 8 -SoundLibrary` | Captura/exportação, USB, SMK25, performance, sequencer, 687 trocas de patch e Sound Editor. |
| PASS | `run_fx_tests.ps1 all`, `run_harmony.ps1 -ReuseObjects` e `run_arp_015.ps1 -Runtime -BaselineRoot <G0.1>` | Regressões de FX, Harmony, retrigger e render ARP-off. |
| PASS | `pio run -d smk-p4 -e guition-editor-8-bench-sample-g2 -e guition-editor-8-bench-sample-g2-fx -j 8` e `check_blueprint_build.py` | ESP-IDF 5.5.2, PlatformIO 6.1.18 e auditoria dos dois opt-ins. |
| BLOCKED | `clang++ -fsanitize=address,undefined` | O WinLibs instalado não inclui o runtime ASan para o linker GNU. O Ubuntu da matriz compila firmware; a suíte UBSan host foi executada localmente no Windows. |
| MANUAL | [Qualificação física](G2_HARDWARE_QUALIFICATION.md) | Guition, SD, ES8311, PCM5102, SMK25, audição e margem real de execução. |

SHA-256 do PCM determinístico do AMY com G2 seca habilitada, G2 desligada e baseline G1: `11FAB98798FB56EC284F0723D115C829643ED0DC41E46FAC926C023761FA6BF5`.

## Benchmark de host

GCC 14.2, Windows x86-64, `-O2`, 10.000 blocos por caso. Os máximos incluem escalonamento. As linhas PCM medem o núcleo DSP, sem Runtime ou LVGL.

| Caso | Média µs/bloco | p99 µs | Máximo µs | Pico PCM16 | RMS | Crest |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| G1 mono (runner G1) | 2,6 | — | 13,8 | — | — | — |
| G2 Classic linear, uma | 23,0 | 46,1 | 3.065,3 | 13.593 | 7.690,9 | 1,77 |
| G2 Classic linear, quatro | 80,5 | 144,8 | 1.061,2 | 13.124 | 3.845,2 | 3,41 |
| G2 Classic linear, oito | 156,0 | 283,9 | 1.104,3 | 11.964 | 2.720,6 | 4,40 |
| G2 Classic sem crossfade, quatro | 83,9 | 158,0 | 13.670,7 | 13.069 | 3.947,3 | 3,31 |
| G2 Classic cúbico, quatro | 111,1 | 184,2 | 761,6 | 13.143 | 3.846,8 | 3,42 |
| G2 SK suavizado, quatro | 264,2 | 422,3 | 3.264,4 | 11.899 | 3.709,5 | 3,21 |

Zero amostras clipadas nos acordes acima. Com descontinuidade intencional, o crossfade reduziu o maior salto de 29.484 para 8 unidades PCM16 nos dois sentidos. O pool ocupa 1.952 bytes no host. O resumo de 644 bytes levou cerca de 5,0 µs para 4.096 frames mono. A carga concorrente no host limita a comparação isolada do custo do crossfade.

Com FX desligados no bus, o impulso de 16.000 saiu a 1.570 no mesmo frame em L e R isolados (−20,2 dB). Senos de 14.000 e 32.767 saíram a 1.373 e 3.215. O seno de pico 8 quantizou a zero. Delay/Reverb mantiveram cauda acima de 2 unidades PCM16 por aproximadamente 1,15 s. O ensaio isolado com EQ, Chorus, Delay e Reverb mediu 69,9 µs por bloco incluindo alternância da entrada e excluindo o sampler.

## Regressões da G1

O ensaio de Sound Library reproduziu 952.086 bytes de pico total acima da baseline tanto na G1 como na G2 com sampler desligado. Só as duas linhas Echo custam 524.336 bytes na ABI host. Echo, Chorus e Reverb, incluindo os buffers de modulação, totalizam 664.912 bytes explicitamente enviados a PSRAM no alvo. A verificação passa com 287.174 bytes comparáveis ao teto host original de 307.200. Os limites de admissão de firmware permanecem os mesmos.

O teste de Performance agora abre PADS e confirma a aba correspondente. Drums e Patterns validam seus avisos reais no preview. A demonstração do Arp foi ajustada à área útil depois da inclusão da barra Ritmo. A cobertura de teclado, troca de tela e soltura de notas continua executada.

## Imagens P4

| Perfil | firmware.bin | DRAM estática (.dram0/.dram1 data+bss) |
| --- | ---: | ---: |
| G1 | 1.765.824 B | 85.600 B |
| G2 seco | 1.781.488 B | 90.160 B |
| G2 FX | 1.782.064 B | 90.160 B |

Os binários G2 foram medidos com `Get-Item` e `riscv32-esp-elf-readelf -SW`. Heap interno, PSRAM em execução, stack, prazo e underruns na Guition estão **NOT RUN**. O resultado de host não é uma estimativa do tempo no ESP32-P4.

## Fixtures WAV

`./smk-p4/tests/run_g2.ps1` gera os WAV PCM16 estéreo de 48 kHz em `build/g2/fixtures`. A origem sintética soma senos de aproximadamente 261,63 Hz e 1.921 Hz. As fixtures têm 320 blocos e recebem Note Off no bloco 240, quando aplicável.

| Arquivo | Parâmetros |
| --- | --- |
| `clean.wav` | Classic, uma voz, linear e one-shot na fundamental. |
| `chromatic.wav` | Classic, uma voz e transposição próxima de uma oitava acima da fundamental. |
| `four-voices.wav` / `eight-voices.wav` | C4/E4/G4/B4, com oitava inferior na versão oito vozes, loop e crossfade. |
| `loop-no-fade.wav` / `loop-fade.wav` | Mesma fonte sustentada, linear, crossfade zero ou 30/127 da faixa. |
| `cubic.wav` | Hermite cúbico, mesma configuração de `loop-fade.wav`. |
| `reverse.wav` | Classic, one-shot reverso. |
| `sk-rough.wav` / `sk-soft.wav` | SK 8 bits/9,38 kHz, Tone 0 ou 110/127. |

`./smk-p4/tests/run_harmony.ps1` prepara objetos de AMY para `./smk-p4/tests/run_g1_runtime.ps1 -G2 -SharedFx`. Este comando gera `sampler-dry.wav` e `sampler-shared-fx.wav` em `build/g2-fx/fixtures`, com 440 Hz à esquerda, 659 Hz à direita e cauda após o gate. A escala do caminho do bus do AMY difere da escala seca. As fixtures permitem comparação e não representam validação subjetiva.
