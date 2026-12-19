// Pure math helpers for P4my Studio contract-driven controls and DSP visualizers.
// Zero DOM dependency so every formula is unit-tested directly in Node.

export const AMY_SAMPLE_RATE_HZ = 48000;
export const AMY_LPF_MIN_Q = 0.51;
export const AMY_LPF_MAX_Q = 8.0;
export const AMY_LPF_MAX_RATIO = 0.45;
export const AMY_LPF_TAPER_RATIO = 0.38;
export const AMY_LPF_MIN_W0 = 0.01 / (2 * Math.PI);

// Exact constants from src/envelope.c (ENVELOPE_NORMAL / false exponential).
export const AMY_ENV_EXP_RATE = -4.328085;
export const AMY_ENV_OVERSHOOT = 1.0 / (1.0 - Math.pow(2, AMY_ENV_EXP_RATE));

export function clamp(value, min, max) {
    if (!Number.isFinite(value)) return min;
    return Math.min(max, Math.max(min, value));
}

export function isBipolarDescriptor(descriptor) {
    return Boolean(descriptor && descriptor.min < 0 && descriptor.max > 0);
}

export function toNormalized(descriptor, value) {
    const {min, max, curve} = descriptor;
    const clamped = clamp(value, min, max);
    if (curve === "logarithmic" && min > 0 && max > min) {
        return Math.log(clamped / min) / Math.log(max / min);
    }
    return max > min ? (clamped - min) / (max - min) : 0;
}

export function fromNormalized(descriptor, t) {
    const {min, max, step, curve} = descriptor;
    const u = clamp(t, 0, 1);
    let value;
    if (curve === "logarithmic" && min > 0 && max > min) {
        value = min * Math.pow(max / min, u);
    } else {
        value = min + u * (max - min);
    }
    if (step > 0) value = Math.round(value / step) * step;
    return clamp(value, min, max);
}

export function stepValue(descriptor, current, steps, {fine = false} = {}) {
    const t = toNormalized(descriptor, current);
    const baseDelta = descriptor.step > 0 && descriptor.max > descriptor.min
        ? Math.max(descriptor.step / (descriptor.max - descriptor.min), 0.005)
        : 0.02;
    const delta = steps * baseDelta * (fine ? 0.1 : 1.0);
    return fromNormalized(descriptor, t + delta);
}

export function formatNumber(value, maxDecimals = 3) {
    if (value == null || !Number.isFinite(value)) return "—";
    return Number(value.toFixed(maxDecimals)).toLocaleString("pt-BR");
}

export function formatParameterValue(descriptor, value) {
    if (value == null || !Number.isFinite(value)) return "—";
    if (descriptor.type === "boolean") return value ? "Ligado" : "Desligado";
    if (descriptor.type === "enum") {
        if (!descriptor.optionLabels) return String(Math.round(value));
        const labels = descriptor.optionLabels.split("|");
        const idx = Math.round(value - descriptor.min);
        return labels[idx] || String(Math.round(value));
    }
    const text = formatNumber(value, descriptor.step >= 1 ? 0 : 3);
    return descriptor.unit ? `${text} ${descriptor.unit}` : text;
}

export function formatCompactValue(descriptor, value) {
    if (value == null || !Number.isFinite(value)) return "—";
    if (descriptor.type === "boolean") return value ? "ON" : "OFF";
    if (descriptor.type === "enum") return formatParameterValue(descriptor, value);
    if (descriptor.unit === "Hz" && value >= 1000) {
        return `${Number((value / 1000).toFixed(2)).toLocaleString("pt-BR")} kHz`;
    }
    if (descriptor.unit === "ms" && value >= 1000) {
        return `${Number((value / 1000).toFixed(2)).toLocaleString("pt-BR")} s`;
    }
    const dec = descriptor.step >= 1 ? 0 : (Math.abs(value) >= 100 ? 0 : (Math.abs(value) >= 10 ? 1 : 2));
    const text = Number(value.toFixed(dec)).toLocaleString("pt-BR");
    return descriptor.unit ? `${text} ${descriptor.unit}` : text;
}

export function availableEnumOptions(descriptor, optionsMask = null) {
    const mask = (optionsMask !== null && optionsMask !== undefined) ? optionsMask : descriptor.options;
    const labels = descriptor.optionLabels ? descriptor.optionLabels.split("|") : [];
    const options = [];
    for (let n = descriptor.min; n <= descriptor.max; n++) {
        const bit = n - descriptor.min;
        if (((mask >>> bit) & 1) === 0) continue;
        const label = labels[bit] ?? String(n);
        if (descriptor.optionLabels && label === "") continue;
        options.push({value: n, label});
    }
    return options;
}

// Exact magnitude response of AMY's dsps_biquad_gen_lpf_f32 (src/filters.c)
// cascaded twice for FILTER_LPF24 (24 dB/oct). Static model based on editor
// cutoff/resonance before per-voice envelope, key tracking, or LFO/CC1 mod.
export function buildLogFreqGrid(count = 140, minHz = 20, maxHz = 20000) {
    const freqs = new Array(count);
    const ratio = maxHz / minHz;
    for (let i = 0; i < count; i++) {
        freqs[i] = minHz * Math.pow(ratio, i / (count - 1));
    }
    return freqs;
}

export const DEFAULT_FILTER_FREQS = buildLogFreqGrid(140, 20, 20000);

export function computeLpf24Coeffs(cutoffHz, resonance, sampleRate = AMY_SAMPLE_RATE_HZ) {
    let f = clamp(cutoffHz / sampleRate, 0.0001, AMY_LPF_MAX_RATIO);
    let q = clamp(resonance, AMY_LPF_MIN_Q, AMY_LPF_MAX_Q);
    if (f > AMY_LPF_TAPER_RATIO) {
        q = AMY_LPF_MIN_Q + (q - AMY_LPF_MIN_Q) * (AMY_LPF_MAX_RATIO - f) / (AMY_LPF_MAX_RATIO - AMY_LPF_TAPER_RATIO);
    }
    const w0 = Math.max(AMY_LPF_MIN_W0, f);
    const c = Math.cos(2 * Math.PI * w0);
    const s = Math.sin(2 * Math.PI * w0);
    const alpha = s / (2 * q);
    const a0 = 1 + alpha;
    return {
        b0: (1 - c) / (2 * a0),
        b1: (1 - c) / a0,
        b2: (1 - c) / (2 * a0),
        a1: (-2 * c) / a0,
        a2: (1 - alpha) / a0,
        effectiveCutoffHz: w0 * sampleRate,
        effectiveQ: q,
        rawClamped: f >= AMY_LPF_MAX_RATIO || w0 > f
    };
}

export function evalBiquadMagSq(coeffs, freqHz, sampleRate = AMY_SAMPLE_RATE_HZ) {
    const w = (2 * Math.PI * freqHz) / sampleRate;
    const cw = Math.cos(w);
    const sw = Math.sin(w);
    const c2w = Math.cos(2 * w);
    const s2w = Math.sin(2 * w);

    const numRe = coeffs.b0 + coeffs.b1 * cw + coeffs.b2 * c2w;
    const numIm = -coeffs.b1 * sw - coeffs.b2 * s2w;
    const denRe = 1 + coeffs.a1 * cw + coeffs.a2 * c2w;
    const denIm = -coeffs.a1 * sw - coeffs.a2 * s2w;

    const numSq = numRe * numRe + numIm * numIm;
    const denSq = Math.max(1e-18, denRe * denRe + denIm * denIm);
    return numSq / denSq;
}

export function computeLpf24Response(cutoffHz, resonance, sampleRate = AMY_SAMPLE_RATE_HZ, freqs = DEFAULT_FILTER_FREQS) {
    const coeffs = computeLpf24Coeffs(cutoffHz, resonance, sampleRate);
    let peakDb = -Infinity;
    let peakFreqHz = coeffs.effectiveCutoffHz;
    const points = freqs.map(freq => {
        // One stage squared magnitude is |H1(jw)|^2; two cascaded identical stages
        // yield |H24(jw)| = |H1(jw)|^2, so dB = 20 * log10(|H1|^2).
        const mag24 = evalBiquadMagSq(coeffs, freq, sampleRate);
        const db = 20 * Math.log10(Math.max(1e-6, mag24));
        if (db > peakDb) {
            peakDb = db;
            peakFreqHz = freq;
        }
        return {freq, db};
    });
    return {
        points,
        coeffs,
        effectiveCutoffHz: coeffs.effectiveCutoffHz,
        effectiveQ: coeffs.effectiveQ,
        peakDb,
        peakFreqHz
    };
}

// AMY ENVELOPE_NORMAL segment curve (src/envelope.c:190-198).
export function amyNormalEnv(v0, v1, t) {
    const u = clamp(t, 0, 1);
    return v0 + (v1 - v0) * AMY_ENV_OVERSHOOT * (1.0 - Math.pow(2, AMY_ENV_EXP_RATE * u));
}

function envSegmentWeight(ms) {
    return Math.max(0.28, Math.log1p(Math.max(0, ms) / 20));
}

export function computeAdsrCurvePoints(
    {attackMs = 10, decayMs = 200, sustainPct = 50, releaseMs = 200},
    {width = 320, height = 132, padX = 14, padTop = 16, padBottom = 22, samplesPerSeg = 22} = {}
) {
    const innerW = Math.max(40, width - padX * 2);
    const innerH = Math.max(40, height - padTop - padBottom);
    const sustainLvl = clamp(sustainPct / 100, 0, 1);

    const holdW = innerW * 0.22;
    const dynamicW = innerW - holdW;
    const wA = envSegmentWeight(attackMs);
    const wD = envSegmentWeight(decayMs);
    const wR = envSegmentWeight(releaseMs);
    const wSum = wA + wD + wR;

    const segA = (wA / wSum) * dynamicW;
    const segD = (wD / wSum) * dynamicW;
    const segR = (wR / wSum) * dynamicW;

    const x0 = padX;
    const xA = x0 + segA;
    const xD = xA + segD;
    const xS = xD + holdW;
    const xR = xS + segR;

    const yOf = lvl => padTop + (1 - clamp(lvl, 0, 1)) * innerH;
    const baseY = yOf(0);
    const coords = [];

    for (let i = 0; i <= samplesPerSeg; i++) {
        const t = i / samplesPerSeg;
        coords.push({x: x0 + t * segA, y: yOf(amyNormalEnv(0, 1, t))});
    }
    for (let i = 1; i <= samplesPerSeg; i++) {
        const t = i / samplesPerSeg;
        coords.push({x: xA + t * segD, y: yOf(amyNormalEnv(1, sustainLvl, t))});
    }
    coords.push({x: xS, y: yOf(sustainLvl)});
    for (let i = 1; i <= samplesPerSeg; i++) {
        const t = i / samplesPerSeg;
        coords.push({x: xS + t * segR, y: yOf(amyNormalEnv(sustainLvl, 0, t))});
    }

    const pathD = coords.map((p, i) => `${i === 0 ? "M" : "L"}${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(" ");
    const fillD = `${pathD} L${xR.toFixed(1)},${baseY.toFixed(1)} L${x0.toFixed(1)},${baseY.toFixed(1)} Z`;

    return {
        pathD,
        fillD,
        baseY,
        topY: yOf(1),
        sustainSpan: {x0: xD, x1: xS, y: yOf(sustainLvl)},
        segments: {x0, xA, xD, xS, xR, innerW, innerH},
        handles: {
            attack: {x: xA, y: yOf(1)},
            sustain: {x: xD, y: yOf(sustainLvl)},
            release: {x: xR, y: baseY}
        }
    };
}

// Generates static SVG polyline coordinates for LFO waveform preview.
// Phase is intentionally static (runtime oscillator phase is not exposed).
export function computeLfoWavePoints(
    waveIndex,
    depthPct,
    rateHz,
    {width = 180, height = 56, padX = 8, padY = 8, samples = 96} = {}
) {
    const innerW = Math.max(24, width - padX * 2);
    const innerH = Math.max(16, height - padY * 2);
    const midY = padY + innerH / 2;
    const amp = (innerH / 2) * Math.max(0.22, clamp(depthPct / 100, 0, 1));
    const cycles = rateHz >= 6 ? 3 : (rateHz >= 1.5 ? 2 : 1);
    const wIdx = Math.round(clamp(waveIndex, 0, 4));
    const points = [];
    for (let i = 0; i <= samples; i++) {
        const u = i / samples;
        const phase = (u * cycles) % 1;
        let sample = 0;
        switch (wIdx) {
            case 0: sample = Math.sin(2 * Math.PI * phase); break;                  // Sine
            case 1: sample = 1 - 4 * Math.abs(Math.round(phase - 0.25) - (phase - 0.25)); break; // Triangle
            case 2: sample = 1 - 2 * phase; break;                                  // Saw down
            case 3: sample = 2 * phase - 1; break;                                  // Saw up
            case 4: sample = phase < 0.5 ? 1 : -1; break;                           // Pulse
        }
        points.push({x: padX + u * innerW, y: midY - sample * amp});
    }
    const pathD = points.map((p, i) => `${i === 0 ? "M" : "L"}${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(" ");
    return {pathD, midY, cycles, points, isZeroDepth: depthPct <= 0.01};
}
