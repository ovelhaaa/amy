# P4my Studio — matriz de capacidades (E0)

Baseline: 2225c64, inspeção de código. Esta é uma matriz inicial por domínio, não um inventário exaustivo de cada elemento HTML. E1/E2 devem gerar inventário legível por máquina e verificar cada controle. A existência de UI ou de uma chamada wire não certifica efeito sonoro, cobertura polifônica, restore ou compatibilidade P4.

Legenda: P = implementação parcial; D = divergência ou defeito demonstrável por código; N = integração não demonstrada; A = infraestrutura disponível, ainda não qualificada. Nenhum item é declarado validado no hardware.

| Domínio | Studio atual | Referência P4 | Status / gap |
| --- | --- | --- | --- |
| Seleção factory | patch-data.js, applyFullPatch | factory_catalog.inc, factory_supported.inc, patch_library.h | P/D: catálogo local, IDs/admissão não negociados; base ignora overrides |
| Estado e histórico | synth-state.js | sound_edit.h, sound_edit_runtime.inc | D: estado fragmentado, early return, undo de knobs não garantido |
| Oscilador genérico | synth-state.js | materialização AMY e capacidades por família | P: comandos genéricos não demonstram equivalência |
| Juno cutoff / res / PWM | juno-editor.js | juno_components.h, sound_edit.h | P/D: unidades e domínios divergentes; controle simultâneo saw/pulse reduzido a saw |
| Juno sub/noise, HPF, LFO, VCA, tracking e env | juno-editor.js | juno_components.h, factory_edit_capabilities.h | D: estado visual presente, tradutor não usa vários desses campos; confirmar admissão P4 antes de habilitar |
| ADSR/EG0/EG1 | synth-state.js, envelope-canvas.js | sound_edit.h | P/D: amp ADSR traduzido, EG1 e restore incompletos; 0 substituído em alguns caminhos |
| FM seis operadores | synth-state.js | fm_topology.h, sound_edit_runtime.inc | D: endereços fixos v2..v7, não comprovados por voz; unidades e algoritmo não tratados plenamente |
| FM SysEx | dx7-sysex-importer.js | topologia nativa e admissão por família | P: parser e wire pré-gerado; fidelidade e exportação não demonstradas |
| Aditivo 16 harmônicos | additive-editor.js | AMY upstream; admissão P4 a verificar | P/N: estado separado, comandos próprios; não presumir suporte no perfil P4 |
| Modulação | mod-matrix.js | sound_edit.h, performance_macros.h | D: lfo1/modwheel e lfo2/bend compartilham índices; slots sobrescrevem coeficientes; sem paridade |
| FX | synth-state.js | fx_state.h, tempo.h, musical_division.h | P/D: níveis e comandos, defaults fixos na carga, chorus e delay sync divergentes |
| Macros | synth-state.js, MIDI Learn | performance_macros.h, performance_factory_routes.h | D: mapeamentos S3 fixos, rotas P4 ausentes |
| MIDI / teclado | keyboard.js, ble-midi.js, midi-learn.js | USB MIDI, MIDI ownership e mapeamento SMK25 | A/P: infraestrutura; confirmar startup, canais, sustain, panic, mapping real |
| Layers/splits | layer-split-manager.js | perfil e runtime P4 a verificar | N: presença web não certifica exportabilidade |
| Sequencer, piano roll, pads | sequencer.js, piano-roll.js, pad-bank.js | step_sequencer.h, pattern_library.h, harmonic_pads.h | P/N: formatos e relógio não compartilhados |
| Harmony, arp, lock | integração web P4 não demonstrada | harmony.h, arpeggiator.h, performance_lock.h | N: falta ponte qualificada |
| Cenas | scene-manager.js | performance_scene.h, performance_scene_store.h | D: contratos e dependências distintos |
| Sample browser | sample-browser.js | audio_capture/sample_library.h, sample_store.h | P/N: não equivale a edição/importação P4 |
| Granular | Granular Lab separado | audio_capture/granular_engine.* | A: referência para integração e equivalência, não incorporado ao Studio |
| WASM / saída | amy-bridge.js, docs/amy.js | runtime_config.h | P/D: bridge declara 44100; P4 declara 48000/256; taxa web real desconhecida, startup/fallback frágeis |
| Medidores/recorder | amy-bridge.js, audio-recorder.js | render e PCM físico | D/P: visualização sintetizada sem analyser; captura real a verificar |
| Presets/backup | hardware-sync.js, backup-manager.js, cpp-generator.js | user_presets*.h, user_preset_nvs_v2.h | D: formatos S3 não correspondem aos codecs P4 |
| Transferência | hardware-sync.js | protocolo P4 a definir/confirmar | D: envio sem ACK/read-back, sucesso antecipado |

## Evidência de findings prioritários

- [synth-state.js](../js/synth-state.js): applyFullPatch retorna após K/base factory e FX iniciais; wire importado só é avaliado depois. applyParamChange não cobre todo o estado. Alguns defaults usam || e substituem zero. Undo/redo repetem applyFullPatch.
- [patch-data.js](../js/patch-data.js): DEFAULT_PATCH_TEMPLATE contém engine_patch: 0.
- [studio-app.js](../js/studio-app.js): knobs chamam setParam sem histórico no drag; import substitui currentPatch antes de aplicar e notifica sucesso sem verificação do motor.
- [juno-editor.js](../js/juno-editor.js): applyJunoState usa cutoff, res, duty, wave e chorus; parâmetros extras não são traduzidos; estado próprio.
- [mod-matrix.js](../js/mod-matrix.js): computeAmyWireCommands compartilha coeficientes para fontes diferentes e sobrescreve slots do mesmo destino/fonte.
- [amy-bridge.js](../js/amy-bridge.js): startAudio pode anunciar playing sem função disponível; noteOn não aguarda startup; sendWire registra fallback; visualizadores simulam quando analyser ausente.
- [hardware-sync.js](../js/hardware-sync.js): packPatchToS3P = cabeçalho + JSON, upload envia patch_save sem confirmação do firmware; usa estado atual, não necessariamente o argumento patchData. Telemetria inicial contém valores não medidos.
- [deploy-pages.yml](../../../.github/workflows/deploy-pages.yml): recompila WASM, sincroniza Studio e verifica existência de arquivos; paths de PR não incluem tools/amy-studio/**; teste funcional do Studio não demonstrado.

## Contrato de inventário E1/E2

Cada controle terá ID estável, domínio, origem/família, unidade, intervalo/enum, default ou origem de leitura, capability predicate, destino de aplicação, persistência, evidência e testes. Distinguir valor original, override desejado e aplicado, além de indicação indisponível/experimental. Para P4 os IDs persistidos 0..57 são definidos em [sound_edit.h](../../../smk-p4/components/amy_runtime/sound_edit.h); disponibilidade varia por família e materialização, não simplesmente 58 controles por timbre. Exemplo: Resonance 0.1..2.0 no contrato P4, Sustain 0..100; não copiar diretamente o range antigo JS. Gerar e verificar manifesto contra C++ para evitar deriva. Mudança de capability exige atualizar teste e documentação. Não renumerar IDs estáveis.
