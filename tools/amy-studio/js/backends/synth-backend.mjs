// Unified musical backend abstraction for AMY Studio.
// Keeps UI surfaces decoupled from Legacy wire commands and P4my Worker/WASM transport.

export const BACKEND_MODES = Object.freeze({
    LEGACY: "legacy",
    P4MY: "p4my"
});

export class SynthBackend {
    constructor(id, label, {experimental = false} = {}) {
        this.id = id;
        this.label = label;
        this.experimental = experimental;
        this.listeners = new Set();
    }

    subscribe(listener) {
        this.listeners.add(listener);
        return () => this.listeners.delete(listener);
    }

    emit(event, payload) {
        for (const listener of this.listeners) listener(event, payload);
    }

    async init() { throw new Error("Not implemented"); }
    async start() { throw new Error("Not implemented"); }
    async stop() { throw new Error("Not implemented"); }
    async dispose() { throw new Error("Not implemented"); }

    getCapabilities() { return {mode: this.id, experimental: this.experimental}; }
    getPatches() { return []; }
    loadPatch() { throw new Error("Not implemented"); }

    noteOn() { return false; }
    noteOff() {}
    setSustain() { return false; }
    setPitchBend() {}
    setModWheel() {}
    handleMidiMessage() {}
    panic() {}

    getParameterDescriptors() { return []; }
    getParameterState() { return null; }
    getAllParameterStates() { return null; }
    setParameter() { return null; }
    resetParameter() { return null; }
    resetAllOverrides() { return null; }

    getState() { return null; }
    getDiagnostics() { return null; }
    async exportPreset() { throw new Error("Not implemented"); }
    async importPreset() { throw new Error("Not implemented"); }
}

export class BackendManager {
    constructor(factories, {onModeChange = () => {}, initialPreferences = {}} = {}) {
        this.factories = new Map(Object.entries(factories));
        this.onModeChange = onModeChange;
        this.active = null;
        this.activeMode = null;
        this.switching = null;
        this.sessionToken = 0;
        this.preferences = {
            octave: 4,
            velocity: 100,
            midiChannel: "",
            midiDeviceId: "",
            latencyProfile: "safe",
            ...initialPreferences
        };
    }

    getPreferences() {
        return {...this.preferences};
    }

    updatePreferences(patch) {
        const next = {...this.preferences};
        if (Number.isInteger(patch.octave) && patch.octave >= 1 && patch.octave <= 7) next.octave = patch.octave;
        if (Number.isInteger(patch.velocity) && patch.velocity >= 1 && patch.velocity <= 127) next.velocity = patch.velocity;
        if (typeof patch.midiChannel === "string") next.midiChannel = patch.midiChannel;
        if (typeof patch.midiDeviceId === "string") next.midiDeviceId = patch.midiDeviceId;
        if (["performance", "balanced", "relaxed", "safe"].includes(patch.latencyProfile)) {
            next.latencyProfile = patch.latencyProfile;
        }
        this.preferences = next;
        return this.getPreferences();
    }

    async switchMode(mode) {
        if (!this.factories.has(mode)) throw new Error(`Backend desconhecido: ${mode}`);
        if (this.activeMode === mode && this.active && !this.switching) return this.active;
        if (this.switching) {
            await this.switching;
            if (this.activeMode === mode && this.active) return this.active;
        }
        const token = ++this.sessionToken;
        const transition = (async () => {
            const previous = this.active;
            const previousMode = this.activeMode;
            this.active = null;
            if (previous) {
                await previous.dispose();
            }
            if (token !== this.sessionToken) return null;
            const next = this.factories.get(mode)(this);
            this.active = next;
            this.activeMode = mode;
            await next.init();
            if (token !== this.sessionToken) {
                await next.dispose();
                return null;
            }
            this.onModeChange({mode, previousMode, backend: next, token, preferences: this.getPreferences()});
            return next;
        })();
        this.switching = transition;
        try {
            return await transition;
        } finally {
            if (this.switching === transition) this.switching = null;
        }
    }
}
