import assert from "node:assert/strict";
import test from "node:test";
import {BACKEND_MODES, BackendManager, SynthBackend} from "../js/backends/synth-backend.mjs";
import {
    IncompatibilityError,
    V2_ENVELOPE_FORMAT,
    V2_MAGIC,
    V2_RECORD_BYTES,
    crc32,
    packV2Envelope,
    parseV2Header,
    unpackV2Input,
    validateV2Compatibility
} from "../js/backends/v2-preset.mjs";
import {P4myReferenceBackend} from "../js/backends/p4my-reference-backend.mjs";
import {ParameterRequestTracker} from "../js/backends/parameter-tracker.mjs";
import {ControlCoalescer} from "../../../labs/p4my-runtime/web/protocol.mjs";
import {Performance, midi} from "../../../labs/p4my-runtime/web/performance.mjs";

function makeV2Record({patchId = 0, family = 1, mode = 0, rom = 0x3e76efb6, maskLo = 0x3, maskHi = 0, name = "Test V2"} = {}) {
    const bytes = new Uint8Array(V2_RECORD_BYTES);
    const view = new DataView(bytes.buffer);
    view.setUint32(0, V2_MAGIC, true);
    view.setUint32(4, 2, true);
    view.setUint32(8, 1, true);
    bytes[12] = patchId & 0xff;
    bytes[13] = (patchId >> 8) & 0xff;
    bytes[14] = (maskHi >>> 24) & 0xff;
    bytes[15] = mode;
    bytes[16] = family;
    bytes[17] = maskHi & 0xff;
    bytes[18] = (maskHi >> 8) & 0xff;
    bytes[19] = (maskHi >> 16) & 0xff;
    view.setUint32(20, maskLo >>> 0, true);
    for (let i = 0; i < Math.min(name.length, 24); i++) bytes[24 + i] = name.charCodeAt(i);
    view.setUint32(152, rom >>> 0, true);
    view.setUint32(156, crc32(bytes.subarray(0, 156)), true);
    return bytes;
}

test("BackendManager switches modes single-flight, disposes previous backend, and preserves compatible preferences", async () => {
    const log = [];
    class FakeBackend extends SynthBackend {
        constructor(id) { super(id, id); }
        async init() { log.push(`init:${this.id}`); }
        async stop() { log.push(`stop:${this.id}`); }
        async dispose() { log.push(`dispose:${this.id}`); }
    }
    const changes = [];
    const manager = new BackendManager({
        [BACKEND_MODES.LEGACY]: () => new FakeBackend("legacy"),
        [BACKEND_MODES.P4MY]: () => new FakeBackend("p4my")
    }, {onModeChange: info => changes.push(info.mode)});

    manager.updatePreferences({octave: 5, velocity: 88, midiChannel: "3", latencyProfile: "safe"});
    await manager.switchMode(BACKEND_MODES.LEGACY);
    await manager.switchMode(BACKEND_MODES.P4MY);
    await manager.switchMode(BACKEND_MODES.LEGACY);

    assert.deepEqual(log, [
        "init:legacy",
        "dispose:legacy",
        "init:p4my",
        "dispose:p4my",
        "init:legacy"
    ]);
    assert.deepEqual(changes, ["legacy", "p4my", "legacy"]);
    assert.deepEqual(manager.getPreferences().octave, 5);
    assert.deepEqual(manager.getPreferences().velocity, 88);
    assert.deepEqual(manager.getPreferences().midiChannel, "3");
    assert.deepEqual(manager.getPreferences().latencyProfile, "safe");
});

test("v2-preset parses headers, checks CRC/ROM/patch/family, and round-trips JSON envelopes", () => {
    const raw = makeV2Record({patchId: 128, family: 0, mode: 2, maskLo: 0x03ffffff, maskHi: 0x00000001, name: "FM Dense"});
    const header = parseV2Header(raw);
    assert.equal(header.crcValid, true);
    assert.equal(header.patchId, 128);
    assert.equal(header.family, 0);
    assert.equal(header.quantized, true);
    assert.equal(header.overrideCount, 27);
    assert.equal(header.name, "FM Dense");
    assert.equal(validateV2Compatibility(header, {patchId: 128, family: 0, romCompatibility: 0x3e76efb6}).ok, true);
    assert.equal(validateV2Compatibility(header, {patchId: 0, family: 1, romCompatibility: 0x3e76efb6}).ok, false);
    assert.equal(validateV2Compatibility(header, {patchId: 128, family: 0, romCompatibility: 0x11111111}).ok, false);

    const envelope = packV2Envelope(raw, {patchName: "BRASS 1", romSha256: "3e76efb6"});
    assert.equal(envelope.format, V2_ENVELOPE_FORMAT);
    assert.ok(envelope.limitations.length >= 4);
    const unpacked = unpackV2Input(new TextEncoder().encode(JSON.stringify(envelope)), "test.p4v2.json");
    assert.equal(unpacked.source, "json-envelope");
    assert.deepEqual(unpacked.header.bytes, raw);

    // Corrupt byte must fail CRC validation.
    const corrupt = raw.slice();
    corrupt[40] ^= 0xff;
    assert.equal(parseV2Header(corrupt).crcValid, false);
    assert.equal(validateV2Compatibility(parseV2Header(corrupt), {patchId: 128, family: 0, romCompatibility: 0x3e76efb6}).ok, false);
});

test("v2-preset rejects legacy S3P and Studio JSON/wire files without silent translation", () => {
    const s3p = new Uint8Array([0x53, 0x33, 0x50, 1, 0, 123, 125]);
    assert.throws(() => unpackV2Input(s3p, "legacy.s3p"), error => error instanceof IncompatibilityError && error.code === "LEGACY_S3P");
    const legacyJson = JSON.stringify({format: "amy-studio", version: 1, origin: "factory", id: 0, name: "Brass", overrides: {}});
    assert.throws(() => unpackV2Input(new TextEncoder().encode(legacyJson), "legacy.json"),
        error => error instanceof IncompatibilityError && error.code === "LEGACY_JSON");
    const wireJson = JSON.stringify({name: "Wire", wireCommand: "i1v0F500Z"});
    assert.throws(() => unpackV2Input(new TextEncoder().encode(wireJson), "wire.json"),
        error => error instanceof IncompatibilityError && error.code === "LEGACY_JSON");
});

test("P4myReferenceBackend rejects incompatible manifest/contract versions cleanly", async () => {
    const badManifest = {
        abi: 1,
        assets: "deadbeef",
        profile: {patchCount: 1, parameterCount: 58, v2RecordBytes: 160},
        patches: [{id: 0, name: "Juno", family: 1, parameters: [0]}],
        parameterContract: {version: 99, totalCount: 61, patchParameterCount: 58, sessionParameterCount: 3, descriptors: []}
    };
    const originalFetch = globalThis.fetch;
    globalThis.fetch = async () => ({ok: true, json: async () => badManifest});
    try {
        const backend = new P4myReferenceBackend(null, {runtimeBase: "http://127.0.0.1/docs/p4my-runtime/"});
        await assert.rejects(() => backend.init(), /Parameter Contract/i);
        assert.ok(backend.engineErrors >= 1);
    } finally {
        globalThis.fetch = originalFetch;
    }
});

test("P4myReferenceBackend rejects unknown parameter IDs without mutating runtime state", async () => {
    const descriptors = [
        {numericId: 0, id: "juno.filter.cutoff", label: "Cutoff", family: "juno", group: "filter", type: "float", scope: "patch", policy: "block", writable: true, min: 20, max: 18000}
    ];
    const manifest = {
        abi: 1,
        assets: "hash",
        profile: {patchCount: 1, parameterCount: 1, v2RecordBytes: 160, romCompatibility: 0x3e76efb6},
        patches: [{id: 0, name: "Brass Set 1", family: 1, parameters: [0]}],
        parameterContract: {version: 1, totalCount: 1, patchParameterCount: 1, sessionParameterCount: 0, descriptors}
    };
    const sent = [];
    const backend = new P4myReferenceBackend(null, {
        runtimeBase: "http://127.0.0.1/docs/p4my-runtime/",
        moduleLoader: async b => {
            b.modules = {
                engineMod: {Engine: class { constructor() { this.phase = "Ativo"; this.accepting = true; this.parameterSnapshot = [{original: 180, applied: 180, manual: 180, overridden: false, options: 0}]; } command(...args) { sent.push(args); return sent.length; } commandAt() { return 1; } async stop() {} }},
                perfMod: {Performance: class { reset() {} result() {} }, midi: () => null},
                pcmMod: {DEFAULT_PROFILE: "safe"},
                protocolMod: {ControlCoalescer: class { enqueue(t, ...a) { sent.push([t, ...a]); } flush() {} clear() {} }}
            };
            return manifest;
        }
    });
    await backend.init();
    assert.equal(backend.setParameter(999, 123), null);
    assert.equal(sent.length, 0);
    assert.match(backend.getParameterRequest(999).status, /desconhecido/i);
    await backend.dispose();
});

async function makeHarnessBackend() {
    const descriptors = [
        {numericId: 0, id: "juno.filter.cutoff", label: "Cutoff", family: "juno", group: "filter", type: "float", scope: "patch", policy: "block", writable: true, min: 20, max: 18000},
        {numericId: 1, id: "juno.filter.resonance", label: "Resonance", family: "juno", group: "filter", type: "float", scope: "patch", policy: "block", writable: true, min: 0.1, max: 2.0},
        {numericId: 64, id: "fx.delay.time", label: "Delay", family: "shared", group: "delay", type: "float", scope: "session", policy: "delay", writable: true, min: 1, max: 1000}
    ];
    const manifest = {
        abi: 1,
        assets: "hash",
        profile: {patchCount: 2, parameterCount: 2, v2RecordBytes: 160, romCompatibility: 0x3e76efb6},
        patches: [
            {id: 0, name: "Brass Set 1", family: 1, parameters: [0, 1]},
            {id: 128, name: "EP 1", family: 0, parameters: []}
        ],
        parameterContract: {version: 1, totalCount: 3, patchParameterCount: 2, sessionParameterCount: 1, descriptors}
    };
    const log = [];
    let seq = 0;
    const timers = [];
    const backend = new P4myReferenceBackend(null, {
        runtimeBase: "http://127.0.0.1/docs/p4my-runtime/",
        moduleLoader: async b => {
            b.modules = {
                engineMod: {
                    Engine: class {
                        constructor() {
                            this.phase = "Ativo";
                            this.accepting = true;
                            this.epoch = 1;
                            this.parameterSnapshot = [
                                {original: 180, applied: 180, manual: 180, overridden: false, options: 0},
                                {original: 0.7, applied: 0.7, manual: 0.7, overridden: false, options: 0},
                                {original: 350, applied: 350, manual: 350, overridden: false, options: 0}
                            ];
                        }
                        command(type, ...args) {
                            const id = ++seq;
                            log.push({seq: id, epoch: this.epoch, type, args});
                            return id;
                        }
                        commandAt(_ts, type, ...args) {
                            return this.command(type, ...args);
                        }
                        patch(id) {
                            this.epoch++;
                            log.push({seq: ++seq, epoch: this.epoch, type: "load", args: [id]});
                            b.handleEngineEvent("reset", {type: "load", args: [id]});
                        }
                        panic() {
                            this.epoch++;
                            log.push({seq: ++seq, epoch: this.epoch, type: "panic", args: []});
                            b.handleEngineEvent("reset", {type: "panic", args: []});
                        }
                        async stop() {}
                    }
                },
                perfMod: {Performance, midi},
                pcmMod: {DEFAULT_PROFILE: "safe"},
                protocolMod: {
                    ControlCoalescer: class extends ControlCoalescer {
                        constructor(send, opts) {
                            super(send, {
                                ...opts,
                                schedule: fn => { timers.push(fn); return timers.length; },
                                cancel: () => {}
                            });
                        }
                    }
                }
            };
            return manifest;
        }
    });
    await backend.init();
    return {backend, log, timers};
}

test("Causal ordering: pending coalesced edits flush strictly before Note On (local & MIDI), never delay releases, and clear on panic/load", async () => {
    const {backend, log} = await makeHarnessBackend();

    // 1. Local/QWERTY Note On after queued edit
    backend.setParameter(0, 1200);
    assert.equal(log.length, 0);
    assert.equal(backend.noteOn("KeyA", 15, 60, 100), true);
    assert.equal(log.length, 2);
    assert.deepEqual([log[0].type, log[0].args], ["edit", [0, 1200]]);
    assert.deepEqual([log[1].type, log[1].args], ["on", [15, 60, 100]]);
    assert(log[0].seq < log[1].seq);

    // 2. Web MIDI Note On after queued edit
    backend.setParameter(0, 2400);
    backend.handleMidiMessage(new Uint8Array([0x90, 64, 96]), 10);
    assert.equal(log.length, 4);
    assert.deepEqual([log[2].type, log[2].args], ["edit", [0, 2400]]);
    assert.deepEqual([log[3].type, log[3].args], ["on", [0, 64, 96]]);
    assert(log[2].seq < log[3].seq);

    // 3. Note Off and Sustain Off MUST NOT flush a queued continuous edit
    backend.setParameter(0, 3200);
    backend.noteOff("KeyA");
    backend.setSustain("ui", 15, false);
    assert.equal(log.at(-1).type, "off");
    assert.equal(backend.coalescer.hasPending(), true);

    // 4. Panic explicitly invalidates queued edit and generation
    backend.panic();
    assert.equal(backend.coalescer.hasPending(), false);
    assert.equal(log.at(-1).type, "panic");
    assert.equal(backend.getParameterRequest(0), null);

    // 5. Patch load explicitly invalidates queued edit
    backend.setParameter(0, 4400);
    backend.loadPatch(128);
    assert.equal(backend.coalescer.hasPending(), false);
    assert.equal(log.at(-1).type, "load");
    assert.equal(backend.getParameterRequest(0), null);

    await backend.dispose();
});

test("Stale parameter ACK guard: older ACK never confirms, replaces, or rejects a newer coalesced intent", async () => {
    const {backend, log} = await makeHarnessBackend();

    // Dispatch edit A (seq 1)
    backend.setParameter(0, 1000, {immediate: true});
    const seqA = log[0].seq;
    assert.equal(backend.getParameterRequest(0).seq, seqA);
    assert.equal(backend.getParameterRequest(0).status, "Aguardando confirmação");

    // Queue edit B (coalesced — MUST NOT inherit seqA!)
    backend.setParameter(0, 2500);
    const reqB = backend.getParameterRequest(0);
    assert.equal(reqB.requested, 2500);
    assert.equal(reqB.inFlight.seq, seqA);
    assert.equal(reqB.queued.value, 2500);
    assert.equal(reqB.pending, true);
    assert.equal(reqB.status, "Aguardando envio");

    // Receive OK ACK for edit A while edit B is still waiting to send
    backend.handleEngineEvent("result", {seq: seqA, epoch: backend.engine.epoch, status: 0});
    const afterOkA = backend.getParameterRequest(0);
    assert.equal(afterOkA.requested, 2500);
    assert.equal(afterOkA.pending, true);
    assert.equal(afterOkA.inFlight, null);
    assert.equal(afterOkA.queued.value, 2500);
    assert.equal(afterOkA.status, "Aguardando envio");
    assert.equal(afterOkA.lastAck.ok, true);

    // Flush edit B -> seq 2; queue edit C; receive ERROR ACK for edit B
    backend.flushParameters();
    const seqB = log[1].seq;
    assert.equal(backend.getParameterRequest(0).inFlight.seq, seqB);
    backend.setParameter(0, 3800);
    backend.handleEngineEvent("result", {seq: seqB, epoch: backend.engine.epoch, status: "Valor fora do domínio"});
    const afterErrB = backend.getParameterRequest(0);
    assert.equal(afterErrB.requested, 3800);
    assert.equal(afterErrB.pending, true);
    assert.equal(afterErrB.error, null);
    assert.equal(afterErrB.status, "Aguardando envio");

    // Flush edit C -> seq 3; ACK seq 3 -> confirmed!
    backend.flushParameters();
    const seqC = log[2].seq;
    backend.handleEngineEvent("result", {seq: seqC, epoch: backend.engine.epoch, status: 0});
    const afterOkC = backend.getParameterRequest(0);
    assert.equal(afterOkC.requested, 3800);
    assert.equal(afterOkC.pending, false);
    assert.equal(afterOkC.status, "Confirmado pelo runtime");

    // Late ACK for old epoch is ignored completely
    backend.setParameter(0, 4100, {immediate: true});
    const seqD = log[3].seq;
    backend.handleEngineEvent("result", {seq: seqD, epoch: backend.engine.epoch - 1, status: "Geração ou comando inválido"});
    assert.equal(backend.getParameterRequest(0).pending, true);
    assert.equal(backend.getParameterRequest(0).error, null);

    await backend.dispose();
});

test("ParameterRequestTracker preserves newer intent across bulk resetAllOverrides and resetParameter", () => {
    const tracker = new ParameterRequestTracker();
    tracker.markDispatched(0, "edit", 1200, 1, 1);
    tracker.handleResult({seq: 1, epoch: 1, status: 0}, 1, [0, 1]);
    tracker.markDispatched(1, "edit", 1.2, 2, 1);
    tracker.beginBulkReset(3, 1);
    // User queues a newer edit for parameter 0 right after clearAll is sent.
    tracker.queueEdit(0, 4500);
    const outcome = tracker.handleResult({seq: 3, epoch: 1, status: 0}, 1, [0, 1]);
    assert.equal(outcome.bulkStatus, "Overrides do patch restaurados");
    // Parameter 0's newer intent MUST survive!
    assert.equal(tracker.get(0).requested, 4500);
    assert.equal(tracker.get(0).pending, true);
    // Parameter 1 had an in-flight request when clearAll ran, so it's not blindly wiped either.
    assert.equal(tracker.get(1).inFlight.seq, 2);
});

test("resetParameter cancels stale queued edit for same ID instead of sending it first", async () => {
    const {backend, log} = await makeHarnessBackend();
    backend.setParameter(0, 999);
    backend.resetParameter(0);
    assert.equal(log.length, 1);
    assert.deepEqual([log[0].type, log[0].args], ["clear", [0]]);
    assert.equal(backend.coalescer.hasPending(), false);
    await backend.dispose();
});
