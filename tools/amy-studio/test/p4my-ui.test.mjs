import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import test from "node:test";
import {fileURLToPath} from "node:url";
import {
    AMY_SAMPLE_RATE_HZ,
    amyNormalEnv,
    availableEnumOptions,
    computeAdsrCurvePoints,
    computeLfoWavePoints,
    computeLpf24Coeffs,
    computeLpf24Response,
    formatCompactValue,
    formatParameterValue,
    fromNormalized,
    isBipolarDescriptor,
    stepValue,
    toNormalized
} from "../js/ui/controls/parameter-math.mjs";
import {JUNO_EDITORIAL_CATEGORIES, getJunoEditorialMeta} from "../js/ui/juno-editorial-tags.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const CONTRACT_INC = path.resolve(HERE, "../../../smk-p4/components/amy_runtime/parameter_contract.inc");

const cutoffDesc = {numericId: 0, id: "juno.filter.cutoff", label: "Filter cutoff", type: "float", unit: "Hz", min: 20, max: 18000, step: 0, curve: "logarithmic"};
const resDesc = {numericId: 1, id: "juno.filter.resonance", label: "Filter resonance", type: "float", unit: "", min: 0.1, max: 2.0, step: 0, curve: "linear"};
const attackDesc = {numericId: 2, id: "juno.envelope.attack", label: "Attack", type: "float", unit: "ms", min: 1, max: 8000, step: 1, curve: "linear"};
const detuneDesc = {numericId: 25, id: "juno.oscillator.detune", label: "Detune", type: "float", unit: "cents", min: -100, max: 100, step: 0, curve: "linear"};
const lfoRateDesc = {numericId: 48, id: "patch.lfo.rate", label: "LFO rate", type: "float", unit: "Hz", min: 0.1, max: 20, step: 0, curve: "logarithmic"};
const modDestDesc = {numericId: 54, id: "patch.mod.destination", label: "Mod dest", type: "enum", unit: "", min: 0, max: 3, step: 1, options: 11, optionLabels: "Off|Vibrato||Cutoff"};

test("logarithmic and linear parameter curves round-trip accurately and clamp bounds", () => {
    for (const hz of [20, 60, 180, 600, 1500, 4800, 12000, 18000]) {
        const t = toNormalized(cutoffDesc, hz);
        assert.ok(t >= 0 && t <= 1);
        const back = fromNormalized(cutoffDesc, t);
        assert.ok(Math.abs(back - hz) / hz < 1e-6, `cutoff ${hz} -> ${back}`);
    }
    // Midpoint of logarithmic 20..18000 is geometric mean = 600 Hz!
    assert.ok(Math.abs(fromNormalized(cutoffDesc, 0.5) - 600) < 0.01);
    assert.equal(fromNormalized(cutoffDesc, -1), 20);
    assert.equal(fromNormalized(cutoffDesc, 2), 18000);

    for (const rate of [0.1, 0.5, 1, 2.5, 5, 12, 20]) {
        const back = fromNormalized(lfoRateDesc, toNormalized(lfoRateDesc, rate));
        assert.ok(Math.abs(back - rate) < 1e-6);
    }

    // Integer step rounding for Juno ADSR attack
    assert.equal(fromNormalized(attackDesc, toNormalized(attackDesc, 123.7)), 124);
    assert.equal(isBipolarDescriptor(detuneDesc), true);
    assert.equal(isBipolarDescriptor(cutoffDesc), false);

    // Fine stepping moves smaller than coarse stepping
    const coarse = stepValue(cutoffDesc, 600, 1, {fine: false});
    const fine = stepValue(cutoffDesc, 600, 1, {fine: true});
    assert.ok(coarse > fine && fine > 600);
});

test("formatting and sparse enum bitmask decoding match contract metadata", () => {
    assert.match(formatParameterValue(cutoffDesc, 1500), /1\.500 Hz/);
    assert.match(formatCompactValue(cutoffDesc, 1500), /1,5 kHz/);
    assert.match(formatCompactValue(attackDesc, 2500), /2,5 s/);
    assert.equal(formatParameterValue(resDesc, 1.25), "1,25");
    assert.deepEqual(availableEnumOptions(modDestDesc, 11), [
        {value: 0, label: "Off"},
        {value: 1, label: "Vibrato"},
        {value: 3, label: "Cutoff"}
    ]);
    // Dynamic mask dropping Cutoff (bit 3) when patch has no filter
    assert.deepEqual(availableEnumOptions(modDestDesc, 3), [
        {value: 0, label: "Off"},
        {value: 1, label: "Vibrato"}
    ]);
});

test("computeLpf24Response accurately models AMY cascaded LPF24 coefficients", () => {
    const lowQ = computeLpf24Response(1000, 0.707, AMY_SAMPLE_RATE_HZ);
    // DC gain near 0 dB
    const dcDb = lowQ.points[0].db;
    assert.ok(Math.abs(dcDb) < 0.2, `Expected ~0 dB at DC, got ${dcDb}`);
    // High frequency attenuation well above cutoff (at 10 kHz, ~10x cutoff => ~ -80 dB for 24 dB/oct!)
    const pt10k = lowQ.points.reduce((best, p) => Math.abs(p.freq - 10000) < Math.abs(best.freq - 10000) ? p : best);
    assert.ok(pt10k.db < -65, `Expected steep LPF24 rolloff at 10 kHz, got ${pt10k.db} dB`);

    // Resonant peak grows strictly with Q
    const hiQ = computeLpf24Response(1000, 2.0, AMY_SAMPLE_RATE_HZ);
    assert.ok(hiQ.peakDb > lowQ.peakDb + 8, `Expected Q=2.0 peak (${hiQ.peakDb}) >> Q=0.707 (${lowQ.peakDb})`);

    // Near Nyquist (f > 0.38 => > 18240 Hz), Q tapers down toward 0.51 as in src/filters.c:48-50
    const tapered = computeLpf24Coeffs(21000, 2.0, AMY_SAMPLE_RATE_HZ);
    assert.ok(tapered.effectiveQ < 1.0 && tapered.effectiveQ >= 0.51);
});

test("computeAdsrCurvePoints models AMY ENVELOPE_NORMAL accurately with illustrative Sustain plateau", () => {
    assert.equal(amyNormalEnv(0, 1, 0), 0);
    assert.ok(Math.abs(amyNormalEnv(0, 1, 1) - 1) < 1e-6);
    assert.ok(amyNormalEnv(0, 1, 0.5) > 0.75, "ENVELOPE_NORMAL curves upward (concave) during attack");

    const geom = computeAdsrCurvePoints({attackMs: 120, decayMs: 400, sustainPct: 60, releaseMs: 800});
    assert.ok(geom.pathD.startsWith("M"));
    assert.ok(geom.fillD.endsWith("Z"));
    assert.ok(geom.handles.attack.y < geom.handles.sustain.y);
    assert.ok(geom.handles.sustain.y < geom.handles.release.y);
    assert.ok(geom.sustainSpan.x1 > geom.sustainSpan.x0);
});

test("computeLfoWavePoints generates valid shapes for all 5 contract LFO waveforms", () => {
    for (let w = 0; w <= 4; w++) {
        const g = computeLfoWavePoints(w, 60, 3.0);
        assert.equal(g.points.length, 97);
        assert.ok(g.pathD.startsWith("M"));
        assert.equal(g.isZeroDepth, false);
    }
    assert.equal(computeLfoWavePoints(0, 0, 1.0).isZeroDepth, true);
    assert.equal(computeLfoWavePoints(0, 50, 0.5).cycles, 1);
    assert.equal(computeLfoWavePoints(0, 50, 2.5).cycles, 2);
    assert.equal(computeLfoWavePoints(0, 50, 10.0).cycles, 3);
});

test("Juno control ID map covers every Juno/shared/session parameter from parameter_contract.inc", () => {
    const src = fs.readFileSync(CONTRACT_INC, "utf8");
    const ids = new Map();
    for (const m of src.matchAll(/P4MY_PARAMETER\(\w+,\s*(\d+),\s*"([^"]+)",.*?,\s*(juno|fm|shared),/g)) {
        ids.set(Number(m[1]), {key: m[2], family: m[3]});
    }
    const expectedJunoAndShared = [
        0, 1, 2, 3, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
        48, 49, 50, 51, 52, 53, 54, 55, 56
    ];
    for (const id of expectedJunoAndShared) {
        assert.ok(ids.has(id), `Missing ID ${id} in parameter_contract.inc`);
        assert.notEqual(ids.get(id).family, "fm", `ID ${id} unexpectedly belongs to FM`);
    }
    // Verify no Juno/shared ID was accidentally left out of our Juno Designer list
    const incJunoIds = [...ids.entries()].filter(([, v]) => v.family !== "fm").map(([k]) => k).sort((a, b) => a - b);
    assert.deepEqual(incJunoIds, expectedJunoAndShared);
});

test("Juno editorial tags map all 128 factory Juno patches separately without invalid categories", () => {
    for (let id = 0; id < 128; id++) {
        const meta = getJunoEditorialMeta(id);
        assert.ok(meta, `Missing editorial meta for Juno #${id}`);
        assert.equal(meta.bank, id < 64 ? "JUNO A" : "JUNO B");
        assert.ok(JUNO_EDITORIAL_CATEGORIES.includes(meta.category), `Invalid category ${meta.category} for #${id}`);
    }
    assert.equal(getJunoEditorialMeta(128), null);
});
