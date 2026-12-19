import {BACKEND_MODES, SynthBackend} from "./synth-backend.mjs";

// Thin adapter around the existing AMY Studio Legacy global modules.
// Preserves legacy behavior untouched while ensuring safe teardown on backend switches.
export class LegacyAmyBackend extends SynthBackend {
    constructor(manager) {
        super(BACKEND_MODES.LEGACY, "AMY Studio Legacy", {experimental: false});
        this.manager = manager;
        this.disposed = false;
    }

    get bridge() { return globalThis.window?.amyAudioBridge ?? null; }
    get stateManager() { return globalThis.window?.synthStateManager ?? null; }
    get keyboard() { return globalThis.window?.studioKeyboard ?? null; }
    get sequencer() { return globalThis.window?.amyStudioSequencer ?? null; }
    get hardwareSync() { return globalThis.window?.esp32HardwareSync ?? null; }

    async init() {
        this.disposed = false;
        if (globalThis.window) globalThis.window.__studioActiveBackend = BACKEND_MODES.LEGACY;
        const prefs = this.manager?.getPreferences?.();
        if (prefs && this.keyboard && Number.isInteger(prefs.octave)) {
            this.keyboard.octave = prefs.octave;
            this.keyboard.renderKeys?.("pianoKeyboardContainer");
            const el = globalThis.document?.getElementById("octaveDisplay");
            if (el) el.innerText = `OCT C${this.keyboard.octave}`;
        }
        this.emit("phase", this.bridge?.isPlaying ? "Ativo" : "Parado");
        return this;
    }

    async start() {
        return this.bridge ? this.bridge.startAudio() : false;
    }

    async stop() {
        if (this.sequencer?.isPlaying) {
            this.sequencer.stop();
            const btnPlay = globalThis.document?.getElementById("btnSeqPlay");
            if (btnPlay) {
                btnPlay.innerText = "▶ PLAY";
                btnPlay.classList.remove("btn-danger");
                btnPlay.classList.add("btn-primary");
            }
        }
        this.clearKeyboard();
        this.bridge?.panic?.();
        if (this.bridge?.context && this.bridge.context.state === "running") {
            try { await this.bridge.context.suspend(); } catch { /* Context may already be closing. */ }
        }
        this.emit("phase", "Parado");
    }

    async dispose() {
        this.disposed = true;
        await this.stop();
        if (this.keyboard) {
            this.manager?.updatePreferences?.({octave: this.keyboard.octave});
        }
        if (globalThis.window) globalThis.window.__studioActiveBackend = null;
        this.listeners.clear();
    }

    clearKeyboard() {
        if (this.keyboard?.activeKeys) {
            for (const note of [...this.keyboard.activeKeys]) {
                this.keyboard.triggerNoteOff?.(note);
            }
            this.keyboard.activeKeys.clear();
        }
        globalThis.document?.querySelectorAll?.(".piano-key, .key-white, .key-black").forEach(k => k.classList.remove("active"));
    }

    getCapabilities() {
        return {
            mode: this.id,
            experimental: false,
            parameterContract: false,
            v2Presets: false,
            legacyS3p: true,
            readback: false,
            sampleRateHz: this.bridge?.sampleRate ?? null
        };
    }

    getPatches() {
        return (globalThis.window?.AMY_FACTORY_PATCHES ?? []).slice(0, 256);
    }

    loadPatch(id) {
        if (id === "custom" || id === null) this.stateManager?.loadCustom();
        else this.stateManager?.loadFactoryPatch(Number(id));
    }

    noteOn(_owner, channel, note, velocity = 100) {
        return this.bridge?.noteOn?.(channel, note, velocity / 127) ?? false;
    }

    noteOff(_owner, channel = 0, note = 60) {
        this.bridge?.noteOff?.(channel, note);
    }

    setSustain(_owner, channel, pressed) {
        return this.bridge?.controlChange?.(channel, 64, pressed ? 127 : 0) ?? false;
    }

    setPitchBend(channel, value) {
        this.bridge?.pitchBend?.(channel, value / 8192);
    }

    setModWheel(channel, value) {
        this.bridge?.controlChange?.(channel, 1, value);
    }

    handleMidiMessage(data) {
        if (data?.length) this.bridge?.sendMidi?.(Array.from(data));
    }

    panic() {
        this.clearKeyboard();
        this.bridge?.panic?.();
    }

    getState() {
        return this.stateManager?.currentPatch ?? null;
    }

    getDiagnostics() {
        return this.bridge?.getMetrics?.() ?? null;
    }

    async exportPreset() {
        const patch = this.stateManager?.exportPatch?.();
        if (!patch || !this.hardwareSync) throw new Error("Exportador legado indisponível");
        return {
            format: "s3p",
            filename: `${patch.name.replace(/\s+/g, "_").toLowerCase()}.s3p`,
            bytes: this.hardwareSync.packPatchToS3P(patch),
            patch
        };
    }

    async importPreset(bytes, filename = "preset.s3p") {
        if (!this.hardwareSync || !this.stateManager) throw new Error("Importador legado indisponível");
        const patch = this.hardwareSync.decodeFile(bytes, /\.s3p$/i.test(filename));
        this.stateManager.importPatch(patch);
        return patch;
    }
}
