import assert from "node:assert/strict";
import {spawnSync} from "node:child_process";
import {createHash, randomUUID} from "node:crypto";
import {mkdirSync, readFileSync, renameSync, writeFileSync} from "node:fs";
import {join, resolve} from "node:path";

const [nativeExe, wasmJs, outputArg] = process.argv.slice(2);
assert(nativeExe && wasmJs && outputArg, "node qualify.mjs NATIVE WASM.js OUTPUT_DIR");
const root = resolve(outputArg);
const run = {id: randomUUID(), startedAt: new Date().toISOString(), status: "running"};
const out = join(root, "runs", run.id);
mkdirSync(out, {recursive: true});
function atomicJson(path, value) {
    const temp = path + "." + run.id + ".tmp";
    writeFileSync(temp, JSON.stringify(value, null, 2) + "\n");
    renameSync(temp, path);
}
function publish(status) {
    run.status = status;
    if (status !== "running") run.finishedAt = new Date().toISOString();
    atomicJson(join(out, "run.json"), run);
}
publish("running");
// Only the start of an execution can update this pointer. An earlier job
// finishing after a concurrent run started cannot replace the current run.
atomicJson(join(root, "current.json"), {id: run.id, manifest: `runs/${run.id}/run.json`});
const oldReport = join(root, "equivalence.json");
try {
    renameSync(oldReport, join(out, "previous-legacy-equivalence.json"));
} catch (error) {
    if (error.code !== "ENOENT") throw error;
}
process.on("exit", () => {
    if (run.status === "running") publish("failed");
});
const fixtures = JSON.parse(readFileSync(new URL("./fixtures.json", import.meta.url)));
const crossLibmUrl = new URL("./fixtures_cross_libm.json", import.meta.url);
let crossLibmFixtures = [];
try {
    crossLibmFixtures = JSON.parse(readFileSync(crossLibmUrl));
} catch (error) {
    if (error.code !== "ENOENT") throw error;
}
const native = [resolve(nativeExe)];
const wasm = [process.execPath, resolve(wasmJs)];
const wasmBinary = readFileSync(resolve(wasmJs.replace(/\.js$/, ".wasm")));
assert(WebAssembly.validate(wasmBinary), "Emscripten executable must contain real WASM");

function call(target, args, expected = 0) {
    const result = spawnSync(target[0], [...target.slice(1), ...args], {
        encoding: "utf8", timeout: 30000, maxBuffer: 8 * 1024 * 1024
    });
    assert.ifError(result.error);
    assert.equal(result.status, expected, `${args.join(" ")}: ${result.stderr}`);
    return result.stdout;
}

function writeJson(name, data) {
    writeFileSync(join(out, name + ".json"), JSON.stringify(data, null, 2) + "\n");
}

const manifests = [native, wasm].map((target, i) => {
    call(target, ["check"]);
    call(target, ["check-contract"]);
    const manifest = JSON.parse(call(target, ["manifest"]));
    const keys = ["sampleRateHz", "blockFrames", "channels", "voices", "oscillatorsPerVoice",
        "patchCount", "romCompatibility", "parameterCount", "v2RecordBytes"];
    manifest.profile = Object.fromEntries(keys.map((key, index) => [key, manifest.profile[index]]));
    if (i) manifest.wasmSha256 = createHash("sha256").update(wasmBinary).digest("hex");
    writeJson(i ? "wasm-build" : "native-build", manifest);
    return manifest;
});
const [a, b] = manifests;
for (const field of ["revision", "sourceSha256", "romSha256", "profile", "definitions", "options", "amyConfig", "patches", "parameterContract"])
    assert.deepEqual(a[field], b[field], field);
const {sampleRateHz, blockFrames, channels, voices, oscillatorsPerVoice, patchCount, romCompatibility} = a.profile;
assert.deepEqual([sampleRateHz, blockFrames, channels, voices, oscillatorsPerVoice], [48000, 256, 2, 8, 8]);
assert.equal(a.patches.length, patchCount);
assert.equal(new Set(a.patches.map(p => p.id)).size, patchCount);
assert.equal(a.romSha256.slice(0, 8), romCompatibility.toString(16));
const descriptors = a.parameterContract.descriptors;
assert.equal(a.parameterContract.totalCount, 61);
assert.equal(a.parameterContract.patchParameterCount, 58);
assert.equal(a.parameterContract.sessionParameterCount, 3);
assert.equal(a.profile.parameterCount, a.parameterContract.patchParameterCount);
assert.equal(descriptors.length, a.parameterContract.totalCount);
assert.equal(descriptors.filter(d => d.scope === "patch").length, 58);
assert.equal(descriptors.filter(d => d.scope === "session").length, 3);
assert.equal(new Set(descriptors.map(p => p.numericId)).size, descriptors.length);
assert.equal(new Set(descriptors.map(p => p.id)).size, descriptors.length);
const sessionIds = new Set(descriptors.filter(d => d.scope === "session").map(d => d.numericId));
for (const patch of a.patches) {
    assert(patch.parameters.every(id => !sessionIds.has(id)), `Session parameter leaked into patch ${patch.id}`);
}
assert(a.patches.find(p => p.id === 0).parameters.length > 10, "Juno #0 preliminary capability list is truncated");
assert(a.patches.find(p => p.id === 128).parameters.length > 25, "FM #128 preliminary capability list is truncated");
const parameterIndex = new Map(descriptors.map((p, i) => [p.numericId, i]));
const blockSamples = blockFrames * channels;
const msPerBlock = blockFrames * 1000 / sampleRateHz;

function stats(pcm, begin = 0, end = pcm.length, other = null) {
    let peak = 0;
    let sum = 0;
    let differingSamples = 0;
    for (let i = begin; i < end; i++) {
        const sample = other ? pcm[i] - other[i] : pcm[i];
        if (other && sample !== 0) differingSamples++;
        peak = Math.max(peak, Math.abs(sample));
        sum += sample * sample;
    }
    return {peak, rms: Math.sqrt(sum / (end - begin)), ...(other ? {differingSamples, totalSamples: end - begin} : {})};
}

function envelope(pcm, [on, off]) {
    const blocks = pcm.length / blockSamples;
    const rms = Array.from({length: blocks}, (_, i) =>
        stats(pcm, i * blockSamples, (i + 1) * blockSamples).rms);
    const peak = Math.max(...rms.slice(on, off));
    const attack = rms.findIndex((value, i) => i >= on && i < off && value >= peak * 0.9);
    // Time until the tail stays below -40 dB relative to pre-release peak block RMS.
    const last = rms.findLastIndex((value, i) => i >= off && value >= peak * 0.01);
    return {attackMs: (attack - on) * msPerBlock,
        releaseMs: last === blocks - 1 ? null : Math.max(0, last + 1 - off) * msPerBlock};
}

function render(target, fixture, label) {
    const script = join(out, fixture.name + ".events");
    const file = join(out, fixture.name + "." + label + ".s16le");
    writeFileSync(script, fixture.blocks + "\n" + fixture.events.map(event => event.join(" ")).join("\n") + "\n");
    const trace = call(target, [fixture.checks ? "render-contract" : "render", script, file]).trim().split(/\r?\n/).map(line => JSON.parse(line));
    writeJson(fixture.name + "." + label + "-state", trace);
    const bytes = readFileSync(file);
    assert.equal(bytes.length, fixture.blocks * blockSamples * 2);
    assert.equal(trace.length, fixture.blocks);
    const pcm = Int16Array.from({length: bytes.length / 2}, (_, i) => bytes.readInt16LE(2 * i));
    for (const [block, patch, active, sustain] of fixture.states) {
        const family = a.patches.find(p => p.id === patch).family;
        assert.deepEqual(trace[block].state.slice(0, 5), [patch, family, 0, active, sustain]);
    }
    if (fixture.effective) {
        const [block, parameter, value] = fixture.effective;
        assert(Math.abs(trace[block].effective[parameter] - value) <= 0.001, fixture.name + " readback");
        assert(trace[block].state[5] > 0);
    }
    for (const [block, id, expected, overridden] of fixture.checks ?? []) {
        const actual = trace[block].parameters[parameterIndex.get(id)];
        if (expected === null) assert.equal(actual, null);
        else {
            assert.equal(actual[3], overridden);
            assert(Math.abs(actual[1] - (expected === "original" ? actual[0] : expected)) < 0.001,
                fixture.name + " parameter " + id + " at " + block);
        }
    }
    if (fixture.fxRevision) assert.equal(trace.at(-1).state[6], fixture.fxRevision);
    for (const {state} of trace) assert.equal(state[8], 0, fixture.name + " engine OOM");
    const [begin, end] = fixture.signal;
    assert(stats(pcm, begin * blockSamples, end * blockSamples).rms > 10, fixture.name + " silent");
    return {pcm, trace};
}

// Compare stereo PCM directly in Int16 LSB. See the qualification report for
// measured error and the reasoning behind these separate sample/RMS budgets.
const limits = {samplePeak: 0, differenceRms: 0, peakDelta: 0, rmsDelta: 0, envelopeMs: msPerBlock};
const report = {runId: run.id, limits, fixtures: {}, crossLibmFixtures: {}, presets: {}};
const audio = new Map();
const failures = [];
for (const fixture of fixtures) {
    const results = [render(native, fixture, "native"), render(wasm, fixture, "wasm")];
    const [left, right] = results;
    audio.set(fixture.name, results);
    for (let block = 0; block < fixture.blocks; block++) {
        assert.deepEqual(left.trace[block].state, right.trace[block].state, fixture.name + " state at " + block);
        if (fixture.checks) {
            assert.deepEqual(left.trace[block].revisions, right.trace[block].revisions);
            left.trace[block].parameters.forEach((value, i) => {
                const other = right.trace[block].parameters[i];
                if (value === null || other === null) assert.equal(value, other);
                else {
                    assert.deepEqual(value.slice(3), other.slice(3));
                    value.slice(0, 3).forEach((field, j) => assert(Math.abs(field - other[j]) < 0.001));
                }
            });
        }
        left.trace[block].effective.forEach((value, i) => {
            const other = right.trace[block].effective[i];
            if (value === null || other === null) assert.equal(value, other);
            else assert(Math.abs(value - other) <= 0.001, fixture.name + " parameter at " + block);
        });
    }
    const nativeStats = stats(left.pcm);
    const wasmStats = stats(right.pcm);
    const diff = stats(left.pcm, 0, left.pcm.length, right.pcm);
    const metrics = {native: nativeStats, wasm: wasmStats, difference: diff};
    if (diff.peak > limits.samplePeak || diff.rms > limits.differenceRms ||
        Math.abs(nativeStats.peak - wasmStats.peak) > limits.peakDelta ||
        Math.abs(nativeStats.rms - wasmStats.rms) > limits.rmsDelta)
        failures.push(fixture.name + " PCM tolerance");
    if (fixture.envelope) {
        metrics.envelope = results.map(({pcm}) => envelope(pcm, fixture.envelope));
        for (const key of ["attackMs", "releaseMs"]) {
            const [first, second] = metrics.envelope.map(item => item[key]);
            if (first === null || second === null || Math.abs(first - second) > limits.envelopeMs)
                failures.push(fixture.name + " " + key);
        }
    }
    if (fixture.baseline) {
        const [start, end] = fixture.effect.map(block => block * blockSamples);
        metrics.effectDifferenceRms = results.map(({pcm}, i) =>
            stats(pcm, start, end, audio.get(fixture.baseline)[i].pcm).rms);
        assert(metrics.effectDifferenceRms.every(rms => rms > 10), fixture.name + " has no audible edit/FX delta");
    }
    report.fixtures[fixture.name] = metrics;
}

// Separately classified cross-libm fixtures (e.g., 1 ULP log2f(2.5f) across GCC vs musl libm).
// Strict 0 LSB gate on fixtures.json remains untouched.
for (const fixture of crossLibmFixtures) {
    const results = [render(native, fixture, "native"), render(wasm, fixture, "wasm")];
    const [left, right] = results;
    for (let block = 0; block < fixture.blocks; block++) {
        assert.deepEqual(left.trace[block].state, right.trace[block].state, fixture.name + " state at " + block);
        if (fixture.checks) {
            assert.deepEqual(left.trace[block].revisions, right.trace[block].revisions);
            left.trace[block].parameters.forEach((value, i) => {
                const other = right.trace[block].parameters[i];
                if (value === null || other === null) assert.equal(value, other);
                else {
                    assert.deepEqual(value.slice(3), other.slice(3));
                    value.slice(0, 3).forEach((field, j) => assert(Math.abs(field - other[j]) < 0.001));
                }
            });
        }
    }
    const nativeStats = stats(left.pcm);
    const wasmStats = stats(right.pcm);
    const diff = stats(left.pcm, 0, left.pcm.length, right.pcm);
    const tol = fixture.tolerance;
    const withinTolerance =
        diff.peak <= tol.samplePeak &&
        diff.rms <= tol.differenceRms &&
        Math.abs(nativeStats.peak - wasmStats.peak) <= tol.peakDelta &&
        Math.abs(nativeStats.rms - wasmStats.rms) <= tol.rmsDelta;
    report.crossLibmFixtures[fixture.name] = {
        classification: fixture.classification,
        cause: fixture.cause,
        tolerance: tol,
        withinTolerance,
        native: nativeStats,
        wasm: wasmStats,
        difference: diff
    };
    if (!withinTolerance) {
        failures.push(fixture.name + " cross-libm tolerance");
    }
}

function crc32(bytes) {
    let crc = 0xffffffff;
    for (const byte of bytes) {
        crc ^= byte;
        for (let bit = 0; bit < 8; bit++) crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
    }
    return (~crc) >>> 0;
}

for (const family of ["juno", "fm"]) {
    const n = join(out, family + ".native.v2");
    const w = join(out, family + ".wasm.v2");
    call(native, ["encode", family, n]);
    call(wasm, ["encode", family, w]);
    call(native, ["decode", family, w]);
    call(wasm, ["decode", family, n]);
    const bytes = readFileSync(n);
    assert.deepEqual(bytes, readFileSync(w));
    assert.equal(bytes[15], family === "fm" ? 2 : 0);
    assert.equal(bytes.readUInt32LE(152), romCompatibility);
    assert.equal(bytes.readUInt32LE(156), crc32(bytes.subarray(0, 156)));
    const bad = join(out, family + ".rejected.v2");
    const corrupt = Buffer.from(bytes);
    corrupt[53] ^= 1;
    const wrongRom = Buffer.from(bytes);
    wrongRom[152] ^= 1;
    wrongRom.writeUInt32LE(crc32(wrongRom.subarray(0, 156)), 156);
    for (const packet of [corrupt, wrongRom]) {
        writeFileSync(bad, packet);
        for (const target of [native, wasm]) call(target, ["decode", family, bad], 2);
    }
    report.presets[family] = {bytes: bytes.length, mode: bytes[15], crc32: bytes.readUInt32LE(156),
        romCompatibility, nativeToWasm: true, wasmToNative: true, badCrcRejected: true, wrongRomRejected: true};
}
report.failures = failures;
writeJson("equivalence", report);
assert.deepEqual(failures, [], "See " + join(out, "equivalence.json"));
publish("passed");
console.log(`PASS: ${fixtures.length} deterministic 0-LSB Native/WASM fixtures, ${crossLibmFixtures.length} cross-libm classified fixture(s), and two cross-target preset records`);
