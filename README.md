# P4my / AMY

**A touchscreen instrument for synthesis, sampling and musical exploration.**

P4my is an independent embedded instrument project built on [AMY](https://github.com/shorepine/amy), the high-performance fixed-point synthesizer library by Brian Whitman and Dan Ellis.

This fork explores how an affordable ESP32-P4 touchscreen board, a compact MIDI controller and a portable synthesis engine can become an expressive, self-contained musical instrument. Alongside the firmware, it develops a browser-based patch editor and a native/WebAssembly laboratory for experimental sound engines.

[![P4 firmware](https://github.com/ovelhaaa/amy/actions/workflows/smk-p4-build.yml/badge.svg)](https://github.com/ovelhaaa/amy/actions/workflows/smk-p4-build.yml)
[![Studio and Lab](https://github.com/ovelhaaa/amy/actions/workflows/deploy-pages.yml/badge.svg)](https://github.com/ovelhaaa/amy/actions/workflows/deploy-pages.yml)
[![Granular validation](https://github.com/ovelhaaa/amy/actions/workflows/p4my-granular.yml/badge.svg)](https://github.com/ovelhaaa/amy/actions/workflows/p4my-granular.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-555555)](LICENSE)

<p align="center">
  <img src="smk-p4/docs/p4my_splash/04_final.png" width="720" alt="P4my boot identity — LVGL capture">
</p>

<p align="center">
  <a href="https://ovelhaaa.github.io/amy/studio/"><strong>AMY Studio</strong></a> ·
  <a href="https://ovelhaaa.github.io/amy/granular/"><strong>Granular Lab</strong></a> ·
  <a href="smk-p4/README.md">Firmware and hardware</a> ·
  <a href="https://github.com/shorepine/amy">Original AMY</a>
</p>

> **Development status:** an active research and musical-instrument prototype, not a finished commercial synthesizer. Earlier firmware revisions have been exercised on physical hardware. Recent UI, sampling and granular features have separate software and hardware qualification gates. The online tools are experimental; Pages availability depends on a successful deployment.

---

## An instrument, not just a synthesis library

P4my is designed around the act of playing: choose a sound, shape it, build a harmonic or rhythmic idea and change timbres without unnecessarily losing the musical context.

<table>
<tr>
<td width="50%"><img src="smk-p4/docs/harmonic_pads_019a_shots/01_perf_stage_refined.png" alt="Performance screen"></td>
<td width="50%"><img src="smk-p4/docs/harmonic_pads_019a1_shots/pads_01_c_major.png" alt="Harmonic pads in C major"></td>
</tr>
<tr>
<td align="center"><strong>Performance</strong> — immediate musical controls</td>
<td align="center"><strong>Harmonic Pads</strong> — playable diatonic chords</td>
</tr>
<tr>
<td><img src="smk-p4/docs/ui_018c2_shots/06_sintese_fm.png" alt="FM synthesis editing screen"></td>
<td><img src="smk-p4/docs/step_sequencer_016c_shots/step-editor.png" alt="Step sequencer editor"></td>
</tr>
<tr>
<td align="center"><strong>Sound design</strong> — synthesis parameters</td>
<td align="center"><strong>Rhythm</strong> — step editing and sequencing</td>
</tr>
</table>

*Actual LVGL host-simulator captures from documented firmware milestones, not concept renders or photographs of a finished device.*

| Area | What P4my explores |
| --- | --- |
| **Synthesis** | AMY-powered Juno-style subtractive and DX7-style FM sounds, factory browsing, live editing, macros and user presets in supported profiles. |
| **Performance** | Touchscreen controls, SMK25 USB MIDI integration, soft takeover and note ownership. |
| **Harmony** | Scale quantization, chord assistance, inversions and eight on-screen diatonic chord pads. |
| **Rhythm** | Arpeggiator, global tempo, tap tempo, synchronized delay, step sequencing and pattern storage. |
| **Continuity** | Selective Performance Lock for FX, harmony, arpeggiator and macros; performance scenes and selective recall under development and qualification. |
| **Sound processing** | Chorus, reverb, delay and EQ, with parameter editing and tempo-aware behavior. |

The supported editor profiles use an eight-voice admission policy; this is a configuration of the instrument, not a general limit of the upstream AMY engine. Not every upstream synthesis feature is exposed or qualified in every P4my profile.

See [Performance Lock](smk-p4/docs/performance_0152_test_results.md), [harmonic pads](smk-p4/docs/harmonic_pads_019a1_ux_hardening_report.md), [rhythm workflow](smk-p4/docs/ui_018c3_rhythm_performance_report.md) and [scene validation](smk-p4/docs/performance_scenes_017b_test_results.md).

## From a recording to a playable texture

The experimental sampling expansion adds a second direction to the instrument: capture a sound, play it chromatically or transform it into a granular texture.

| Engine / milestone | Scope |
| --- | --- |
| **G0.1 — Capture** | Mono recording using the onboard ES8311 path and WAV export to microSD in an opt-in profile. |
| **G1 — PCM** | Sample loading, playback, WAV import and an explicit audio-engine router. |
| **G2 — Sampler** | Four-voice PCM playback, ADSR, looping, SAMPLE editor and CLASSIC/SK mode; an alternative FX-routing profile. |
| **G3/G4 — GRAIN** | Up to 16 grains and four emitters in the experimental profile, Freeze, Hold, Reverse, position/shape controls, scale/chord-aware pitch spread and contextual SMK25 mapping. |

The GRAIN engine is designed to make short recordings into playable drones, evolving soundscapes and rhythmic textures. Its control surface combines direct touch editing with physical knobs and pads.

**[GRAIN quickstart](docs/G4_MANUAL.md)** · [Granular architecture](docs/G3_GRANULAR_ARCHITECTURE.md) · [SMK25 mapping](docs/G4_SMK25_MAPPING.md) · [Physical qualification](docs/G4_HARDWARE_QUALIFICATION.md)

Recording, PCM and GRAIN are separate opt-in firmware milestones. G4 physical audio, SD, USB MIDI and sustained runtime qualification remain pending; persistent granular presets and granular Performance Lock are not yet complete.

## Hardware and software architecture

```mermaid
flowchart TB
    TOUCH["800 × 480 touchscreen / LVGL"] --> CTRL["Control and UI backend"]
    MIDI["SMK25 / USB MIDI"] --> CTRL
    CTRL --> OWNER["Audio Owner / engine routing"]
    OWNER --> AMY["AMY synthesis"]
    OWNER --> PCM["PCM sampler"]
    OWNER --> GRAIN["Granular engine"]
    CAP["ES8311 capture / microSD"] --> STORE["Sample store"]
    STORE --> PCM
    STORE --> GRAIN
    AMY --> OUT["PCM output / I2S"]
    PCM --> OUT
    GRAIN --> OUT
    OUT --> DAC["PCM5102A stereo DAC"]
```

*Conceptual architecture across the standalone and experimental sampling profiles; not every block is enabled at the same time.*

| Component | Reference configuration |
| --- | --- |
| MCU | ESP32-P4, Guition reference board |
| Display | 800 × 480 capacitive touchscreen, LVGL 9.3 |
| Output | External PCM5102A stereo I2S DAC |
| Capture | Onboard ES8311 codec / microphone path, experimental |
| Storage | microSD and NVS, depending on the feature |
| Controller | SMK25 USB MIDI keyboard, knobs and pads |
| Audio profile | 48 kHz / 256 frames in the editor and granular bench configuration |
| Toolchain | PlatformIO, ESP-IDF 5.5.2, pinned pioarduino platform |

The standalone instrument uses the AMY core in this repository rather than requiring an additional synthesis MCU. The application layer manages voices, note lifetimes, control snapshots, patch changes and musical timing. Board-specific display, touch, USB and audio handling are kept separate from the musical engine.

The documented reference board is JC4880P443C_I_W / JC-ESP32P4-M3. Similar-looking Guition boards may have different wiring, display controllers or USB power arrangements; follow the exact hardware profile and electrical checks in the firmware documentation.

### Build the firmware

From the repository root, after installing the pinned PlatformIO dependencies:

```bash
pio run -d smk-p4 -e guition-editor-8
```

For the qualified-bench workflow, consult the [firmware README](smk-p4/README.md) before selecting an I2S/USB-enabled profile or flashing. The experimental GRAIN image can be built with:

```bash
pio run -d smk-p4 -e guition-editor-8-bench-granular-g3
```

A successful compilation does not establish electrical compatibility or authorize flashing an unverified board. The firmware README retains the detailed milestone history, setup commands and qualification procedures.

## AMY Studio — sound design in the browser

**[Open the experimental Studio](https://ovelhaaa.github.io/amy/studio/)**

AMY Studio is a browser-based patch editor and librarian built around the actual AMY WebAssembly engine. Its long-term goal is to provide an efficient way to design sounds, audition them faithfully and exchange validated presets with the embedded instrument.

The current E1 implementation focuses on a reliable foundation: factory selection, supported Juno/custom parameters, global effects, state validation, undo/redo and local preset serialization. Unsupported editing paths are gated rather than advertised as functional.

Full P4my sound-editor parity, comprehensive FM editing, hardware synchronization and a verified firmware-compatible preset format are ongoing work. In particular, local Studio JSON should not be treated as a P4my hardware preset without a validated conversion contract.

[Studio source](tools/amy-studio) · [E1 report](tools/amy-studio/docs/STUDIO_E1_REPORT.md) · [Capability matrix](tools/amy-studio/docs/STUDIO_CAPABILITY_MATRIX.md) · [Target architecture](tools/amy-studio/docs/STUDIO_ARCHITECTURE.md)

Local development:

```bash
npm --prefix tools/amy-studio test
make deploy-web
npm --prefix tools/amy-studio start
```

See the [Pages workflow](.github/workflows/deploy-pages.yml) for the exact WASM rebuild, asset staging and browser validation procedure.

## Granular Lab — listen, measure, compare

**[Open the experimental Granular Lab](https://ovelhaaa.github.io/amy/granular/)**

The laboratory exercises the granular DSP in native and WebAssembly builds independently of the embedded UI. It supports reference fixtures, real-time experimentation, comparison and preset JSON within the lab.

```bash
cmake -S labs/granular -B build/grain-native -DCMAKE_BUILD_TYPE=Release
cmake --build build/grain-native -j
ctest --test-dir build/grain-native --output-on-failure
```

See [the Native/WASM laboratory guide](docs/G3_WASM_LAB.md), [lab source](labs/granular) and [G4 validation](docs/G4_TEST_RESULTS.md) for fixture generation and browser build commands. The Studio and Granular Lab are separate applications deployed through the same Pages workflow.

## Evidence and engineering discipline

The project preserves host regressions, instrumented firmware results, PCM comparisons, LVGL captures and explicit qualification limits. This makes musical behavior and embedded constraints part of the development process.

| Documented milestone | Evidence |
| --- | --- |
| Performance 0.15.2 | Selective context preservation tested; physical flash/readback recorded with 3,584 B free Audio Owner stack in that session. [Report](smk-p4/docs/performance_0152_test_results.md) |
| Harmonic Pads 0.19-A.1 | Owner-confirmed pad states, eight-voice admission, a bounded Hold safety lease and 19 LVGL host captures. Physical qualification deferred. [Report](smk-p4/docs/harmonic_pads_019a1_ux_hardening_report.md) |
| Granular G4 | ESP32-P4 firmware build, host DSP/UI regressions and Linux sanitizer validation reported. Native/WASM comparison across 20 scenarios reported maximum peak error of 0.001274 FS. Local browser smoke was incomplete; physical G4 tests remain pending. [Report](docs/G4_TEST_RESULTS.md) |
| Studio E1 | State, ROM-derived defaults, preset validation and audio bridge corrections with explicit unsupported-feature gates. [Report](tools/amy-studio/docs/STUDIO_E1_REPORT.md) |

These are revision-specific observations, not a new test of the current repository HEAD. A host pass does not establish hardware deadline compliance, acoustic fidelity or rehearsal readiness.

## Repository map

| Location | Purpose |
| --- | --- |
| [smk-p4](smk-p4) | P4my standalone firmware, hardware adapters, UI and qualification |
| [smk-s3](smk-s3) | Separate ESP32-S3 embedded instrument application |
| [src](src) / [amy](amy) | AMY C synthesis engine and Python bindings |
| [tools/amy-studio](tools/amy-studio) | Experimental browser editor |
| [labs/granular](labs/granular) | Native/WASM granular DSP laboratory |
| [shared/smk_protocol](shared/smk_protocol) | Shared application protocol |
| [docs](docs) | AMY documentation, web assets and P4my research notes |

The SMK-S3 application retains its own PlatformIO environments, timing policies and source-specific note ownership. See its [real-time results](smk-s3/docs/phase25_realtime_results.md) and [note routing report](smk-s3/docs/phase3a_note_routing_results.md). It is not required to run P4my in standalone mode.

## Direction

The next priorities are physical qualification of the newer instrument features, reliable performance and preset workflows, full Studio-to-firmware semantic compatibility, and further development of expressive sampling and granular controls.

P4my and this fork's application-layer work are developed by [Alexandre Lunelli da Silva](https://github.com/ovelhaaa), Brazil. Technical discussion and collaboration are welcome via [Issues](https://github.com/ovelhaaa/amy/issues).

## Credits and license

**AMY is the original work of Brian Whitman and Dan Ellis (Shore Pine Sound Systems).** P4my builds on their synthesizer and ecosystem; it does not claim authorship of the upstream engine. See [the upstream AMY repository](https://github.com/shorepine/amy), [AMYboard](https://amyboard.com), [Tulip](https://tulip.computer) and [Alles](https://github.com/shorepine/alles).

The repository retains AMY's [MIT license](LICENSE) and original copyright notice. Third-party components retain their respective licenses and attribution.

---

## AMY synthesis engine — upstream overview

AMY is a fast and small music synthesizer library written in C with (so far) Python, Arduino, Javascript and GDScript bindings. It can easily be embedded into almost any program, architecture or microcontroller. 

It can be used as a very good analog-type synthesizer (Juno-6 style) a FM synthesizer (DX7 style), a partial breakpoint synthesizer (Alles machine or Atari AMY), a [very good synthesized piano](https://shorepine.github.io/amy/piano.html), a sampler or wavetable synth (where you load in your own PCM data), a drum machine (808-style PCM samples are included), or as a lower level toolkit to make your own combinations of oscillators, filters, LFOs and effects. AMY supports MIDI internally and can manage synthesizer note messages for you, including voice stealing and assigning controller changes. 

<a href="https://amyboard.com"><img src="https://camo.githubusercontent.com/5b351578a01aae63aa032964bedbbc42bc2d3fe124743da6d1b3a0e303e7733b/68747470733a2f2f616d79626f6172642e636f6d2f696d672f616d79626f6172645f707265766965772e706e67" width=400></a>

Check out the [AMYboard](https://amyboard.com) - the perfect hardware to run AMY on.


We've run AMY on:
 * [the web](https://shorepine.github.io/amy/)
 * Mac, Linux, and [Windows](windows/README.md), and small Linux devices like the Raspberry Pi
 * ESP32, ESP32S3 (Xtensa)
 * ESP32-P4, ESP32-C3, C6 (RISC-V)
 * Pi Pico RP2040, the Pi Pico 2 RP2350
 * [NRF52 series](https://github.com/jgartrel/amy_synth_nrf52_example)
 * Teensy 3.6, Teensy 4.1
 * Playdate and Electro-Smith Daisy (ARM Cortex M7)
 * iOS devices
 * [Godot game engine](docs/godot.md)
 * And certainly much more

AMY is highly optimized for polyphony and poly-timbral operation on even the lowest power and constrained RAM microcontroller but can scale to as many oscillators as you want. 

AMY powers the multi-speaker mesh synthesizer [Alles](https://github.com/shorepine/alles), as well as the [Tulip Creative Computer](https://tulip.computer). Let us know if you use AMY for your own projects and we'll add it here!

AMY was built by [Dan Ellis](https://research.google/people/DanEllis/) and [Brian Whitman](https://notes.variogram.com), and would love your contributions.

[![shore pine sound systems discord](https://raw.githubusercontent.com/shorepine/tulipcc/main/docs/pics/shorepine100.png) **Chat about AMY on our Discord!**](https://discord.gg/TzBFkUb8pG)

## More information

 * [**Interactive AMY tutorial**](https://shorepine.github.io/amy/tutorial.html)
 * [**AMY API**](docs/api.md)
 * [**AMY Synthesizer Details**](docs/synth.md)
 * [**AMY's MIDI specification**](docs/midi.md)
 * [**AMY in Arduino Getting Started**](docs/arduino.md)
 * [**Other AMY web demos**](https://shorepine.github.io/amy/)

AMY supports

 * MIDI input support and synthesizer voice management, including voice stealing, controllers and per-channel multi-timbral operation
 * A strong Juno-6 style analog synthesizer
 * An operator / algorithm-based frequency modulation (FM) synth, modeled after the DX-7
 * PCM sampler, reading from a baked-in buffer of percussive and misc samples, or by loading samples into RAM, or playing from files on disk directly, with loop points and base midi note
 * Wavetable oscillator
 * karplus-strong string with adjustable feedback 
 * An arbitrary number of band-limited oscillators, each with adjustable frequency, pan, phase, amplitude:
   * pulse (+ adjustable duty cycle), sine, saw (up and down), triangle, noise 
 * Stereo audio input or audio buffers in code can be used as an oscillator for real time audio effects
 * Biquad low-pass, bandpass or hi-pass filters with cutoff and resonance, can be assigned to any oscillator
 * Reverb, echo and chorus effects, set globally
 * An additive partial synthesizer
 * Each oscillator has 2 envelope generators, which can modify any combination of amplitude, frequency, PWM duty, filter cutoff, or pan over time
 * Each oscillator can also act as an modulator to modify any combination of parameters of another oscillator, for example, a bass drum can be indicated via a half phase sine wave at 0.25Hz modulating the frequency of another sine wave. 
 * Control of overall gain and 3-band EQ
 * 300+ built in preset patches for PCM, DX7, piano and Juno-6
 * A front end for DX7 and Juno-6 SYSEX patches and conversion setup commands 
 * Built-in event clock and pattern sequencer, clocked by rendered samples so it works in real-time and offline rendering
 * Multi-core (including microcontrollers) for rendering if available
 * File transfer to the host 

The FM synth provides a Python library, [`fm.py`](https://github.com/shorepine/amy/blob/main/amy/fm.py) that can convert any DX7 patch into an AMY patch.

The Juno-6 emulation provides [`juno.py`](https://github.com/shorepine/amy/blob/main/amy/juno.py) and can read in Juno-6 SYSEX patches and convert them into AMY patches.

[The partials-driven piano voice and the code to generate the partials are described here](https://shorepine.github.io/amy/piano.html).

## Using AMY in Arduino

AMY will run on many modern microcontrollers under Arduino. On most platforms, we handle sending audio out to an I2S interface and handling MIDI input. Some platforms support more features than others. 

**Please see our more detailed [Getting Started on Arduino](docs/arduino.md) page for more details.**

## Using AMY in Python on any platform

You can `import amy` in Python and have it render either out to your speakers or to a buffer of samples you can process on your own. To install the `amy` library, run `pip install .`. You can also run `make test` to install the library and run a series of tests.

[**Please see our interactive AMY tutorial for more tips on using AMY**](https://shorepine.github.io/amy/tutorial.html)

## Using AMY on the web

We provide an `emscripten` port of AMY that runs in Javascript. [See the AMY web demos](https://shorepine.github.io/amy/). To build for the web, use `make docs/amy.js`. It will generate `amy.js` in `docs/`.  

## Using AMY in any other software

To use AMY in your own software, simply copy the .c and .h files in `src` to your program and compile them. No other libraries should be required to synthesize audio in AMY. 

To run a simple C example on many platforms:

```
make
./amy-example # you should hear tones out your default speaker, use ./amy-example -h for options
```

## AMY quickstart

[**Please see our interactive AMY tutorial for more tips on using AMY**](https://shorepine.github.io/amy/tutorial.html)

## MIDI mode

AMY provides a [MIDI mode](docs/midi.md) by default that lets you control many parts of AMY over MIDI. You can even control the underlying oscillators over SYSEX. See our [MIDI documentation](docs/midi.md) for more details. The simplest way to use AMY is to start it and them play MIDI notes to it. By default, AMY boots with a Juno-6 patch 0 on MIDI channel 1.

In Python:

```python
>>> import amy; amy.live(default_synths=1)
>>> # play MIDI notes using system MIDI
```

In C: 

```c
amy_config = amy_default_config();
amy_start(amy_config);
amy_live_start();
// play MIDI notes using system MIDI or UART MIDI on microcontrollers
```

In Javascript (see [minimal.html](docs/minimal.html) for the full example): 

```html
<script type="text/javascript" src="amy.js"></script>
<script type="text/javascript" src="amy_connector.js"></script>
<script>
    // You have to start AMY on a user click for audio to work 
    document.body.addEventListener('click', amy_js_start, true); 
</script>
<!-- Now play MIDI notes over webMIDI -->
```

AMY supports [note commands, some MIDI controllers, and program changes to change the patch.](docs/midi.md)


## Controlling AMY in code

Presumably you'd like to explicitly tell AMY what to play. You can control AMY from almost anything. We mostly work in Python, C or Javascript, but AMY has been built to work with anything that can send a string.

AMY has two API interfaces: _wire messages_ and `amy_event`. An AMY wire message is a string that looks like `v0n50l1K130i1iv4Z`, with each letter corresponding to a field (like `v0` means `oscillator 0`, `n50` means midi note 50, `K130` means patch number 130, etc.) Wire messages are converted into `amy_event`s within AMY once received. 

So in C, or JS, you'd fill an `amy_event` struct to define a single event of the synthesizer. For example, that wire message above is:

```c
amy_event e = amy_default_event();
e.osc = 0;
e.patch_number = 130;
e.velocity = 1;
e.midi_note = 50;
e.synth = 1;
e.num_voices = 4;
amy_add_event(&e);
```

In Python, we provide the `amy` package that generates wire messages from a Pythonic `amy.send(**kwargs)`. In Python, you'd do

```python
amy.send(osc=0, patch=130, vel=1, note=50, synth=1, num_voices=4)
```

Wire messages are used in AMY as a compact serialization of AMY events and become useful when communicating between AMY and other programs that may not be linked together. For example, [Alles](https://github.com/shorepine/alles) uses wire messages over Wi-Fi UDP to control a mesh of AMY synthesizers. [Tulip Web](https://tulip.computer/run) sends wire messages from the Micropython web process to the AudioWorklet running AMY on the web. We also store the Juno-6 and DX7 patches within AMY itself using wire messages, which helps keep the code size down. 

You can also send wire messages over SYSEX to AMY, if you want to control AMY over MIDI beyond the default MIDI mode. [See our MIDI documentation for more details.](docs/midi.md)

It's good to understand what wire messages are but you don't need to construct them directly if you're linking AMY in your software. Use `amy_event` or `amy.send()` in Python to control AMY for almost all use cases.

## More information

 * [**Interactive AMY tutorial**](https://shorepine.github.io/amy/tutorial.html)
 * [**AMY API**](docs/api.md)
 * [**AMY Synthesizer Details**](docs/synth.md)
 * [**AMY's MIDI specification**](docs/midi.md)
 * [**AMY in Arduino Getting Started**](docs/arduino.md)
 * [**AMY in Godot**](docs/godot.md)
 * [**AMY on Windows**](windows/README.md)
 * [**Other AMY web demos**](https://shorepine.github.io/amy/)

 [![shore pine sound systems discord](https://raw.githubusercontent.com/shorepine/tulipcc/main/docs/pics/shorepine100.png) **Chat about AMY on our Discord!**](https://discord.gg/TzBFkUb8pG)

---

<details>
<summary>Historical voxP4 firmware notes (archived context, not current build instructions)</summary>

## Historical voxP4 firmware notes

ESP-IDF firmware foundation for a low-latency ESP32-P4 vocal processor. The
historical milestone deliberately implements the measurable audio core—not pitch
detection or harmonization. The original description is retained below for historical reference; the current root `specs.md` describes SMK-S3, not voxP4. Build and milestone instructions below have not been revalidated against the consolidated tree.

### Current architecture

Mono I2S/DMA input → 80 Hz DF-II-transposed HPF → click-safe gate → soft-knee
compressor → interpolated stereo delay → three-allpass diffuser and normalized
8-line Hadamard FDN → safety limiter → stereo I2S/DMA output. Effects have cheap
bypasses and all buffers are allocated during initialization. The audio task does
not allocate, log, access files, or lock. An atomic seqlock mailbox exposes the
latest `PitchResult` without implementing a detector.

The codec-neutral I2S adapter uses stereo slots matching the configured PCM width
and performs block PCM ↔ float conversion outside interrupts. Board pin/codec control remains a board
integration responsibility. Hot delay/FDN buffers use normal internal-capable
allocation in this milestone; their measured sizes are exposed for boot reports.
PCM16, left-aligned PCM24, and PCM32 slots have matching ESP-IDF transfer and
conversion paths. Mono input selects the left slot; stereo input is safely mixed
to the engine's mono bus.

Runtime parameter writes use a bounded, non-blocking SPSC queue. The audio task
drains it only at block boundaries, so control-core updates cannot race DSP state
or expose partial coefficient sets. Profiling similarly publishes coherent
cross-core snapshots through a 32-bit-atomic seqlock instead of sharing mutable
64-bit counters.

### Build for ESP32-P4

ESP-IDF **5.3 or newer** is expected because the component uses the standard-mode
channel I2S driver. Configure the target and board pins before running:

```sh
idf.py set-target esp32p4
idf.py build
idf.py flash monitor
```

### Host tests

```sh
cmake -S tests -B build-host
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure
(cd build-host && ./fdn_ir)
```

Tests cover all biquad modes, DC rejection, bypass, finite/stable output, gate,
compressor curve, smoothing monotonicity, circular delay wrap, normalized
Hadamard energy, FDN silence and a ten-second bounded impulse response. See
[`docs/benchmarking.md`](docs/benchmarking.md) for target profiling, memory,
latency, deadline, and impulse-response procedures.

### Next milestone

Add an analysis tap with ×4 downsampling, asynchronous YIN/MPM, voiced/unvoiced
classification, refined pitch marks, and TD-PSOLA. WSOLA, harmony voices, MIDI,
formants, correction, and vocoder remain intentionally unimplemented.

</details>
