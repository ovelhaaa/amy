import {BACKEND_MODES, SynthBackend} from "./synth-backend.mjs";
import {IncompatibilityError, packV2Envelope, unpackV2Input, validateV2Compatibility} from "./v2-preset.mjs";
import {ParameterRequestTracker} from "./parameter-tracker.mjs";

const CONTRACT_ABI = 1;
const CONTRACT_PARAM_VERSION = 1;

function resolveRuntimeBase(explicitBase) {
    if (explicitBase) {
        const href = new URL(explicitBase, globalThis.document?.baseURI ?? import.meta.url).href;
        return href.endsWith("/") ? href : href + "/";
    }
    const meta = globalThis.document?.querySelector?.('meta[name="p4my-runtime-base"]')?.getAttribute("content");
    const raw = meta || "/docs/p4my-runtime/";
    const href = new URL(raw, globalThis.document?.baseURI ?? import.meta.url).href;
    return href.endsWith("/") ? href : href + "/";
}

function verifyManifestStructure(manifest) {
    if (!manifest || manifest.abi !== CONTRACT_ABI) {
        throw new Error(`ABI incompatível no manifesto P4my (esperado ${CONTRACT_ABI}, recebido ${manifest?.abi}).`);
    }
    const contract = manifest.parameterContract;
    if (!contract || contract.version !== CONTRACT_PARAM_VERSION || !Array.isArray(contract.descriptors)) {
        throw new Error(`Versão do Parameter Contract incompatível (esperado ${CONTRACT_PARAM_VERSION}).`);
    }
    const patchCount = contract.descriptors.filter(d => d.scope === "patch").length;
    const sessionCount = contract.descriptors.filter(d => d.scope === "session").length;
    if (contract.totalCount !== undefined && contract.totalCount !== contract.descriptors.length) {
        throw new Error("Contagem total do Parameter Contract divergente do catálogo de descritores.");
    }
    if (contract.patchParameterCount !== undefined && contract.patchParameterCount !== patchCount) {
        throw new Error("Contagem de parâmetros de patch divergente no manifesto.");
    }
    if (contract.sessionParameterCount !== undefined && contract.sessionParameterCount !== sessionCount) {
        throw new Error("Contagem de parâmetros de sessão divergente no manifesto.");
    }
    if (patchCount !== manifest.profile?.parameterCount ||
        patchCount + sessionCount !== contract.descriptors.length) {
        throw new Error("Manifesto inconsistente entre perfil e descritores.");
    }
    if (!Array.isArray(manifest.patches) || manifest.patches.length !== manifest.profile?.patchCount) {
        throw new Error("Catálogo de patches incompleto no manifesto.");
    }
    if (!manifest.assets || typeof manifest.assets !== "string") {
        throw new Error("Caminho de assets ausente no manifesto P4my.");
    }
    return manifest;
}

// Reuses the qualified P4my Live Lab modules (engine, worker, worklet, protocol, performance, pcm)
// directly from the staged build artifact — zero duplicated transport or MIDI ownership code.
export class P4myReferenceBackend extends SynthBackend {
    constructor(manager, {runtimeBase = null, moduleLoader = null, coalescingMs = 16} = {}) {
        super(BACKEND_MODES.P4MY, "P4my Studio Reference", {experimental: true});
        this.manager = manager;
        this.runtimeBase = resolveRuntimeBase(runtimeBase);
        this.moduleLoader = moduleLoader;
        this.coalescingMs = coalescingMs;
        this.disposed = false;
        this.lifecycleToken = 0;

        this.manifest = null;
        this.assetsUrl = null;
        this.modules = null;
        this.engine = null;
        this.performance = null;
        this.coalescer = null;

        this.desiredPatch = null;
        this.state = null;
        this.metrics = null;
        this.timing = null;
        this.queue = null;
        this.rate = null;
        this.transition = null;
        this.engineErrors = 0;
        this.lastError = null;
        this.tracker = new ParameterRequestTracker();
        this.parameterRequests = this.tracker.map;
        this.resetRequestSeq = undefined;

        this.midiAccess = null;
        this.midiInput = null;
        this.midiInputId = "";
        this.midiChannelFilter = "";
        this.midiMonitor = [];
        this.midiStatus = "Desativado";
        this.dispatchTimestamp = undefined;
    }

    async init() {
        this.disposed = false;
        const token = ++this.lifecycleToken;
        if (globalThis.window) globalThis.window.__studioActiveBackend = BACKEND_MODES.P4MY;
        const prefs = this.manager?.getPreferences?.() ?? {};
        this.midiChannelFilter = prefs.midiChannel ?? "";
        this.midiInputId = prefs.midiDeviceId ?? "";

        try {
            const manifest = await this.loadRuntimeModules();
            if (this.disposed || token !== this.lifecycleToken) return this;
            this.manifest = manifest;
            this.desiredPatch = manifest.patches[0]?.id ?? 0;
            this.setupEngineAndPerformance();
            this.emit("ready", {manifest: this.manifest, desiredPatch: this.desiredPatch});
            this.emit("phase", this.engine.phase);
            return this;
        } catch (error) {
            this.lastError = error.message || String(error);
            this.engineErrors++;
            this.emit("error", this.lastError);
            throw error;
        }
    }

    async loadRuntimeModules() {
        if (this.moduleLoader) return this.moduleLoader(this);
        const manifestResponse = await fetch(new URL("./build.json", this.runtimeBase));
        if (!manifestResponse.ok) {
            throw new Error(`Falha ao carregar manifesto P4my (HTTP ${manifestResponse.status}).`);
        }
        const manifest = verifyManifestStructure(await manifestResponse.json());
        const assetsUrl = new URL(`./${manifest.assets}/`, this.runtimeBase).href;
        this.assetsUrl = assetsUrl;
        const [engineMod, perfMod, pcmMod, protocolMod] = await Promise.all([
            import(assetsUrl + "engine.mjs"),
            import(assetsUrl + "performance.mjs"),
            import(assetsUrl + "pcm.mjs"),
            import(assetsUrl + "protocol.mjs")
        ]);
        engineMod.validateManifest?.(manifest);
        this.modules = {engineMod, perfMod, pcmMod, protocolMod};
        return manifest;
    }

    setupEngineAndPerformance() {
        const {engineMod, perfMod, protocolMod} = this.modules;
        this.descriptorById = new Map(this.manifest.parameterContract.descriptors.map(d => [d.numericId, d]));
        this.indexById = new Map(this.manifest.parameterContract.descriptors.map((d, i) => [d.numericId, i]));

        this.engine = new engineMod.Engine((type, value) => {
            if (this.disposed) return;
            this.handleEngineEvent(type, value);
        });
        this.performance = new perfMod.Performance(
            (...args) => {
                // Guarantee causal ordering: any pending continuous edit applies strictly
                // before a new Note On across QWERTY, touch, Web MIDI, and API callers,
                // while Note Off / Sustain Off / All Notes Off / Sound Off / Panic never wait.
                if (args[0] === "on" && args[3] > 0) {
                    this.coalescer?.flush();
                } else if (args[0] === "panic") {
                    this.coalescer?.clear("Geração invalidada");
                }
                return this.engine.commandAt(this.dispatchTimestamp ?? performance.now(), ...args);
            },
            owner => this.emit("ownerLost", owner)
        );
        this.coalescer = new protocolMod.ControlCoalescer(
            (type, ...args) => this.dispatchParameterCommand(type, args),
            {
                intervalMs: this.coalescingMs,
                onCoalesced: (key, prev) => {
                    if (prev?.type === "edit") {
                        this.tracker.markCoalesced(prev.args[0]);
                    }
                },
                onInvalidated: (key, prev, reason) => {
                    if (prev?.type === "edit") {
                        const id = prev.args[0];
                        const updated = this.tracker.invalidateQueued(id, reason);
                        if (updated) this.emit("parameterRequest", {id, request: updated});
                    }
                }
            }
        );
    }

    dispatchParameterCommand(type, args) {
        if (!this.engine) return null;
        const seq = this.engine.command(type, ...args);
        if (type === "edit" || type === "clear") {
            const id = args[0];
            const requested = type === "clear" ? "Original" : args[1];
            const req = this.tracker.markDispatched(id, type, requested, seq, this.engine.epoch);
            this.emit("parameterRequest", {id, request: req});
        }
        return seq;
    }

    handleEngineEvent(type, value) {
        switch (type) {
            case "phase":
                if (value !== "Ativo") this.coalescer?.clear("Geração invalidada");
                this.emit("phase", value);
                break;
            case "closed":
                this.emit("closed", value);
                break;
            case "reset":
                this.coalescer?.clear("Geração invalidada");
                this.performance?.reset();
                this.tracker.clearAll();
                this.resetRequestSeq = undefined;
                if (!value) {
                    this.state = this.metrics = this.timing = this.queue = this.rate = null;
                }
                this.emit("reset", value);
                break;
            case "result":
                this.performance?.result(value);
                this.handleParameterResult(value);
                this.emit("result", value);
                break;
            case "state":
                this.state = value;
                this.emit("state", value);
                break;
            case "metrics":
                this.metrics = value;
                this.emit("metrics", value);
                break;
            case "timing":
                this.timing = value;
                this.emit("timing", value);
                break;
            case "queue":
                this.queue = value;
                this.emit("queue", value);
                break;
            case "transition":
                this.transition = value;
                this.emit("transition", value);
                break;
            case "rate":
                this.rate = value;
                this.emit("rate", value);
                break;
            case "error":
                this.engineErrors++;
                this.lastError = String(value);
                this.emit("error", this.lastError);
                break;
        }
    }

    handleParameterResult(result) {
        const patchIds = this.manifest?.parameterContract?.descriptors
            ? this.manifest.parameterContract.descriptors.filter(d => d.scope === "patch").map(d => d.numericId)
            : [];
        const {bulkStatus, changedIds} = this.tracker.handleResult(result, this.engine?.epoch, patchIds);
        if (bulkStatus !== null) {
            this.resetRequestSeq = undefined;
            this.emit("bulkStatus", bulkStatus);
        }
        for (const id of changedIds) {
            const request = this.tracker.get(id);
            if (request) this.emit("parameterRequest", {id, request});
        }
        if (changedIds.length) this.emit("parameterRequestsChanged", this.parameterRequests);
    }

    async start({patch = undefined, profile = undefined} = {}) {
        if (this.disposed || !this.engine || !this.manifest) return false;
        this.lastError = null;
        const targetPatch = patch ?? this.desiredPatch ?? this.manifest.patches[0].id;
        const targetProfile = profile ?? this.manager?.getPreferences?.().latencyProfile ?? this.modules.pcmMod.DEFAULT_PROFILE;
        this.desiredPatch = targetPatch;
        this.manager?.updatePreferences?.({latencyProfile: targetProfile});
        await this.engine.start(this.manifest, targetPatch, targetProfile);
        return true;
    }

    async stop() {
        this.coalescer?.clear();
        this.performance?.reset();
        if (this.engine) await this.engine.stop();
    }

    async dispose() {
        this.disposed = true;
        this.lifecycleToken++;
        this.detachMidiInput();
        if (this.midiAccess) {
            this.midiAccess.onstatechange = null;
            this.midiAccess = null;
        }
        this.coalescer?.clear();
        this.performance?.reset();
        if (this.engine) {
            await this.engine.stop();
        }
        if (globalThis.window?.__studioActiveBackend === BACKEND_MODES.P4MY) {
            globalThis.window.__studioActiveBackend = null;
        }
        this.listeners.clear();
    }

    detachMidiInput() {
        if (this.midiInput) {
            this.midiInput.onmidimessage = null;
            this.midiInput = null;
        }
    }

    get accepting() {
        return Boolean(!this.disposed && this.engine?.accepting);
    }

    getCapabilities() {
        return {
            mode: this.id,
            experimental: true,
            parameterContract: true,
            parameterContractVersion: this.manifest?.parameterContract?.version ?? null,
            totalParameterCount: this.manifest?.parameterContract?.totalCount ?? 0,
            patchParameterCount: this.manifest?.parameterContract?.patchParameterCount ?? 0,
            sessionParameterCount: this.manifest?.parameterContract?.sessionParameterCount ?? 0,
            v2Presets: true,
            v2RecordBytes: this.manifest?.profile?.v2RecordBytes ?? 160,
            legacyS3p: false,
            readback: true,
            sampleRateHz: this.manifest?.profile?.sampleRateHz ?? 48000,
            blockFrames: this.manifest?.profile?.blockFrames ?? 256,
            voices: this.manifest?.profile?.voices ?? 8,
            oscillators: 64,
            patchCount: this.manifest?.profile?.patchCount ?? 0,
            musicalProfile: this.manifest?.musicalProfile ?? "guition-editor-8"
        };
    }

    getPatches() {
        return this.manifest?.patches ?? [];
    }

    loadPatch(id) {
        const numericId = Number(id);
        if (!this.manifest?.patches.some(p => p.id === numericId)) return false;
        this.coalescer?.clear();
        this.desiredPatch = numericId;
        this.engine?.patch(numericId);
        this.emit("patchRequested", numericId);
        return true;
    }

    atInputTime(timestamp, action) {
        const prev = this.dispatchTimestamp;
        this.dispatchTimestamp = timestamp;
        try { return action(); }
        finally { this.dispatchTimestamp = prev; }
    }

    noteOn(owner, channel, note, velocity, timestamp = performance.now()) {
        if (!this.accepting || !this.performance) return false;
        return this.atInputTime(timestamp, () => this.performance.on(owner, channel, note, velocity));
    }

    noteOff(owner, timestamp = performance.now()) {
        if (!this.performance) return;
        this.atInputTime(timestamp, () => this.performance.off(owner));
    }

    setSustain(owner, channel, pressed, timestamp = performance.now()) {
        if (!this.performance) return false;
        return this.atInputTime(timestamp, () => this.performance.pedal(owner, channel, pressed));
    }

    setPitchBend(channel, value, timestamp = performance.now(), {immediate = false} = {}) {
        if (!this.accepting) return;
        this.atInputTime(timestamp, () => {
            if (immediate) {
                this.coalescer?.flush();
                this.engine.commandAt(timestamp, "bend", channel, 0, Math.round(value));
            } else {
                this.coalescer?.enqueue("bend", channel, 0, Math.round(value));
            }
        });
    }

    setModWheel(channel, value, timestamp = performance.now(), {immediate = false} = {}) {
        if (!this.accepting) return;
        this.atInputTime(timestamp, () => {
            if (immediate) {
                this.coalescer?.flush();
                this.engine.commandAt(timestamp, "mod", channel, 0, Math.round(value));
            } else {
                this.coalescer?.enqueue("mod", channel, 0, Math.round(value));
            }
        });
    }

    handleMidiMessage(data, timestamp = performance.now()) {
        if (!this.modules) return;
        const message = this.modules.perfMod.midi(data);
        const bytes = Array.from(data, v => v.toString(16).padStart(2, "0")).join(" ");
        this.midiMonitor.unshift(`${Math.round(timestamp)} ms  ${bytes}${message ? `  ch ${message.channel + 1} ${message.type}` : ""}`);
        this.midiMonitor.length = Math.min(6, this.midiMonitor.length);
        this.emit("midiMonitor", this.midiMonitor.slice());
        if (!message || !this.accepting) return;
        if (this.midiChannelFilter && Number(this.midiChannelFilter) !== message.channel + 1) return;
        const {type, id, channel, value} = message;
        const owner = `midi:${channel}:${id}`;
        this.atInputTime(timestamp, () => {
            if (type === "on") this.performance.on(owner, channel, id, value);
            else if (type === "off") this.performance.off(owner);
            else if (type === "sustain") this.performance.pedal(`midi-pedal:${channel}`, channel, value);
            else if (type === "channelOff") {
                this.performance.channelOff(channel, value, src => src.startsWith("midi:") || src.startsWith("midi-pedal:"));
            } else if (type === "bend") {
                this.coalescer?.cancelKey?.(`bend:${channel}`, "Substituído por MIDI");
                this.engine.commandAt(timestamp, "bend", channel, 0, value);
            } else if (type === "mod") {
                this.coalescer?.cancelKey?.(`mod:${channel}`, "Substituído por MIDI");
                this.engine.commandAt(timestamp, "mod", channel, 0, value);
            }
        });
    }

    async enableMidi() {
        if (!navigator.requestMIDIAccess) {
            this.midiStatus = "Web MIDI indisponível neste navegador";
            this.emit("midiPorts", {ports: [], selectedId: "", status: this.midiStatus});
            throw new Error(this.midiStatus);
        }
        this.midiAccess = await navigator.requestMIDIAccess({sysex: false});
        this.midiAccess.onstatechange = () => this.refreshMidiPorts();
        this.refreshMidiPorts();
    }

    selectMidiDevice(id) {
        this.midiInputId = id;
        this.manager?.updatePreferences?.({midiDeviceId: id});
        this.refreshMidiPorts();
    }

    selectMidiChannel(channel) {
        this.midiChannelFilter = channel;
        this.manager?.updatePreferences?.({midiChannel: channel});
        this.panic();
    }

    refreshMidiPorts() {
        if (!this.midiAccess || this.disposed) return;
        const ports = [...this.midiAccess.inputs.values()].filter(port => port.state === "connected");
        if (!this.midiInputId) this.midiInputId = ports[0]?.id ?? "";
        const next = ports.find(port => port.id === this.midiInputId) ?? null;
        if (this.midiInput !== next) {
            if (this.midiInput) {
                this.midiInput.onmidimessage = null;
                this.panic();
            }
            this.midiInput = next;
            if (this.midiInput) {
                this.midiInput.onmidimessage = event => this.handleMidiMessage(event.data, event.timeStamp);
            }
        }
        this.midiStatus = this.midiInput ? "Conectado" : "Aguardando dispositivo";
        this.emit("midiPorts", {
            ports: ports.map(p => ({id: p.id, name: p.name || p.id})),
            selectedId: this.midiInputId,
            status: this.midiStatus
        });
    }

    panic() {
        this.coalescer?.clear();
        this.engine?.panic();
    }

    getParameterDescriptors() {
        return this.manifest?.parameterContract?.descriptors ?? [];
    }

    getParameterState(id) {
        const index = this.indexById?.get(Number(id));
        if (index === undefined) return null;
        return this.engine?.parameterSnapshot?.[index] ?? null;
    }

    getAllParameterStates() {
        return this.engine?.parameterSnapshot ?? null;
    }

    getParameterRequest(id) {
        return this.parameterRequests.get(Number(id)) ?? null;
    }

    setParameter(id, value, {immediate = false} = {}) {
        const numericId = Number(id);
        const descriptor = this.descriptorById?.get(numericId);
        if (!descriptor) {
            const req = this.tracker.markUnknown(numericId, value);
            this.emit("parameterRequest", {id: numericId, request: req});
            return null;
        }
        if (!this.accepting) return null;
        const numericValue = Number(value);
        if (immediate || descriptor.policy === "topology" || descriptor.type !== "float") {
            // Drop any older queued edit for this same ID instead of sending it right before the override.
            this.coalescer?.cancelKey?.(`edit:${numericId}`, "Substituído por envio imediato");
            if (descriptor.policy === "topology") {
                this.coalescer?.flush();
            }
            return this.dispatchParameterCommand("edit", [numericId, numericValue]);
        }
        // Track visual pending intent without inheriting any prior in-flight seq.
        const req = this.tracker.queueEdit(numericId, numericValue);
        this.emit("parameterRequest", {id: numericId, request: req});
        return this.coalescer?.enqueue("edit", numericId, numericValue) ?? null;
    }

    flushParameters() {
        return this.coalescer?.flush() ?? [];
    }

    resetParameter(id) {
        const numericId = Number(id);
        // Never flush a stale queued edit for the same ID immediately before clearing it.
        this.coalescer?.cancelKey?.(`edit:${numericId}`, "Substituído por restauração");
        return this.dispatchParameterCommand("clear", [numericId]);
    }

    resetAllOverrides() {
        // Cancel queued patch edits (IDs < 58) so stale edits cannot land around clearAll.
        const patchIds = this.manifest?.parameterContract?.descriptors
            ? this.manifest.parameterContract.descriptors.filter(d => d.scope === "patch").map(d => d.numericId)
            : [];
        for (const id of patchIds) {
            this.coalescer?.cancelKey?.(`edit:${id}`, "Substituído por restauração do patch");
        }
        this.resetRequestSeq = this.engine?.command("clearAll");
        this.tracker.beginBulkReset(this.resetRequestSeq, this.engine?.epoch);
        this.emit("bulkStatus", this.resetRequestSeq ? "Restauração pendente" : "Restauração recusada");
        return this.resetRequestSeq;
    }

    getState() {
        return this.state;
    }

    getDiagnostics() {
        return {
            manifest: this.manifest,
            phase: this.engine?.phase ?? "Parado",
            profile: this.engine?.session?.profile ?? null,
            sampleRate: this.rate,
            baseLatency: this.engine?.session?.context?.baseLatency ?? null,
            outputLatency: this.engine?.session?.context?.outputLatency ?? null,
            epoch: this.engine?.session ? this.engine.epoch : null,
            state: this.state,
            metrics: this.metrics,
            timing: this.timing,
            queue: this.queue,
            transition: this.transition,
            engineErrors: this.engineErrors,
            lastError: this.lastError,
            midiStatus: this.midiStatus,
            comm: this.engine?.getCommunicationMetrics?.() ?? null,
            coalescedControls: this.coalescer?.coalescedCount ?? 0
        };
    }

    exportParameterSnapshot() {
        const descriptors = this.getParameterDescriptors();
        const states = this.getAllParameterStates();
        return {
            version: this.manifest?.parameterContract?.version ?? 1,
            patch: this.state?.patch ?? null,
            generation: this.state?.generation ?? null,
            patchRevision: this.state?.patchRevision ?? null,
            editRevision: this.state?.editRevision ?? null,
            fxRevision: this.state?.fxRevision ?? null,
            transportEpoch: this.engine?.epoch ?? null,
            parameters: descriptors.map((descriptor, i) => {
                const request = this.parameterRequests.get(descriptor.numericId);
                return {
                    descriptor,
                    available: states ? Boolean(states[i]) : null,
                    state: states?.[i] ?? null,
                    requested: request?.requested ?? null,
                    result: request?.status ?? null
                };
            })
        };
    }

    async exportPreset() {
        if (!this.accepting || !this.engine) {
            throw new Error("Inicie o áudio P4my para exportar um snapshot V2.");
        }
        this.coalescer?.flush();
        const response = await this.engine.saveV2();
        if (response.status || !response.v2Bytes) {
            throw new Error(`Falha ao gerar snapshot V2: ${response.status}`);
        }
        const patch = this.manifest.patches.find(p => p.id === this.state?.patch);
        const envelope = packV2Envelope(response.v2Bytes, {
            patchName: patch?.name ?? "",
            romSha256: this.manifest.romSha256,
            revision: this.manifest.revision
        });
        return {
            format: "p4v2",
            bytes: response.v2Bytes,
            envelope,
            filenameBase: `p4my-patch-${envelope.patchId}`
        };
    }

    inspectPreset(bytes, filename = "") {
        const unpacked = unpackV2Input(bytes, filename);
        const compat = validateV2Compatibility(unpacked.header, {
            patchId: this.state?.patch,
            family: this.state?.family,
            romCompatibility: this.manifest?.profile?.romCompatibility
        });
        return {...unpacked, compatibility: compat};
    }

    async importPreset(bytes, filename = "") {
        if (!this.accepting || !this.engine) {
            throw new Error("Inicie o áudio P4my para restaurar um snapshot V2.");
        }
        const inspected = this.inspectPreset(bytes, filename);
        if (!inspected.compatibility.ok) {
            throw new IncompatibilityError(inspected.compatibility.errors.join(" "), "V2_COMPAT");
        }
        this.coalescer?.flush();
        const response = await this.engine.restoreV2(inspected.header.bytes);
        if (response.status) {
            throw new Error(`Runtime recusou restauração V2: ${response.status}`);
        }
        this.emit("v2Restored", {header: inspected.header, response});
        return {header: inspected.header, response};
    }
}
