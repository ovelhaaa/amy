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
