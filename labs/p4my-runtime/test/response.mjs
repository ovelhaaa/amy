const RATE = 48000;
const THRESHOLD = 32 / 32768;
const WINDOW = 48;
const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
const frames = ms => Math.round(ms * RATE / 1000);

function rms(pcm, frame, size = WINDOW) {
    let energy = 0;
    for (let i = frame; i < frame + size; i++) energy += pcm[i] ** 2;
    return Math.sqrt(energy / size);
}

function onset(pcm, start, end, audible) {
    // Persistence over two windows avoids treating a zero crossing as release.
    for (let frame = start; frame + 2 * WINDOW < end; frame += 12) {
        if ((rms(pcm, frame) >= THRESHOLD) === audible &&
            (rms(pcm, frame + WINDOW) >= THRESHOLD) === audible) return frame;
    }
    return null;
}

function pitchChange(pcm, start, end) {
    // FM 128 at MIDI 69, centered and +2 semitones. Compare the correlation
    // at both periods over three cycles and require two consecutive matches.
    const correlation = (frame, period) => {
        let sum = 0, a = 0, b = 0;
        for (let i = frame; i < frame + 320; i++) {
            sum += pcm[i] * pcm[i + period];
            a += pcm[i] ** 2;
            b += pcm[i + period] ** 2;
        }
        return sum / Math.sqrt(a * b);
    };
    const bent = frame => correlation(frame, 97) > .8 &&
        correlation(frame, 97) > correlation(frame, 109) + .08;
    for (let frame = start; frame + 500 < end; frame += 24)
        if (bent(frame) && bent(frame + 48)) return frame + 48 + 320 + 97;
    return null;
}

function distribution(values) {
    if (!values.length) return {count: 0};
    const sorted = values.slice().sort((a, b) => a - b);
    const mean = sorted.reduce((sum, value) => sum + value, 0) / sorted.length;
    const percentile = p => sorted[Math.ceil(p * sorted.length) - 1];
    const histogram = {};
    for (const value of sorted) {
        const ms = Math.floor(value / 48);
        histogram[ms] = (histogram[ms] || 0) + 1;
    }
    return {count: sorted.length, mean, median: (sorted[(sorted.length - 1) >> 1] + sorted[sorted.length >> 1]) / 2,
        p95: percentile(.95), p99: percentile(.99), min: sorted[0], max: sorted.at(-1),
        stddev: Math.sqrt(sorted.reduce((sum, value) => sum + (value - mean) ** 2, 0) / sorted.length),
        histogram1ms: histogram};
}

async function reference(assets) {
    const {Runtime} = await import(assets + "runtime.mjs");
    const module = await WebAssembly.compileStreaming(fetch(assets + "p4my.wasm"));
    const runtime = new Runtime(module);
    runtime.begin();
    const block = runtime.profile.blockFrames;
    const pcm = new Float32Array(120 * block);
    const pitch = 69;
    try {
        const events = new Map([[0, ["load", 128]], [1, ["echo", 120, 0, 0]], [16, ["on", 0, pitch, 96]],
            [44, ["bend", 0, 0, 8191]], [72, ["off", 0, pitch]]]);
        for (let i = 0; i < 120; i++) {
            const event = events.get(i);
            if (event) runtime.check(runtime.command({type: event[0], args: event.slice(1)}), event[0]);
            const stereo = runtime.render();
            for (let j = 0; j < block; j++) pcm[i * block + j] = stereo[2 * j] / 32768;
        }
    } finally {
        runtime.end();
    }
    const offset = (value, blockIndex) => value == null ? null : value - blockIndex * block;
    return {
        patch: 128, note: pitch, velocity: 96, echoMix: 0, block,
        attackFrames: offset(onset(pcm, 16 * block, 44 * block, true), 16),
        bendDetectionFrames: offset(pitchChange(pcm, 44 * block, 72 * block), 44),
        releaseFrames: offset(onset(pcm, 72 * block, pcm.length, false), 72)
    };
}

export async function measureResponse(engine, assets, cycles, playing) {
    const calibration = await reference(assets);
    const {context, gain} = engine.session;
    await context.audioWorklet.addModule("/qualification/capture.mjs");
    const capture = new AudioWorkletNode(context, "p4my-qualification-capture");
    const chunks = [];
    capture.port.onmessage = ({data}) => chunks.push(data);
    gain.connect(capture).connect(context.destination);
    const events = [], switches = [];
    const now = () => Math.round(context.currentTime * RATE);
    const send = (type, ...args) => {
        if (!engine.command(type, ...args)) throw Error(`Command refused in response test: ${type}`);
    };
    function mark(kind, limit, action) {
        const frame = now();
        action();
        events.push({kind, frame, end: frame + frames(limit)});
    }
    const chord = [48, 52, 55, 59, 64, 67, 69, 72];
    try {
        engine.patch(128);
        await playing();
        send("echo", 120, 0, 0);
        await pause(220);
        for (let i = 0; i < cycles; i++) {
            mark("noteOn", 95, () => send("on", 0, 69, 96));
            await pause(105 + i % 11);
            mark("bend", 95, () => send("bend", 0, 0, 8191));
            await pause(105);
            mark("noteOff", 155, () => send("on", 0, 69, 0));
            await pause(160);
            send("bend", 0, 0, 0);
            mark("chord", 95, () => { for (const note of chord) send("on", 0, note, 96); });
            await pause(100);
            send("sustain", 0, 0, 1);
            for (const note of chord) send("off", 0, note);
            await pause(75);
            mark("sustainOff", 155, () => send("sustain", 0, 0, 0));
            await pause(160);
            mark("retrigger", 95, () => send("on", 0, 69, 96));
            await pause(105);
            send("off", 0, 69);
            await pause(160);
        }
        for (const patch of [0, 128, 0, 128]) {
            send("echo", 120, .55, .5);
            send("on", 0, 60, 100);
            await pause(260);
            const requested = now();
            engine.patch(patch);
            await playing();
            const start = {...engine.session.pcmStart};
            await pause(65); // Known no-input window for pre-note tail measurement.
            const noteRequest = now();
            send("on", 0, 60, 100);
            await pause(160);
            switches.push({patch, requested, noteRequest, ...start, end: now()});
            send("allOff", 0);
            await pause(200);
        }
        await pause(200);
    } finally {
        gain.disconnect(capture);
        capture.disconnect();
        capture.port.close();
    }
    const origin = chunks[0]?.frame;
    if (origin == null) throw Error("No PCM captured");
    const pcm = new Float32Array(chunks.at(-1).frame + chunks.at(-1).samples.length - origin);
    let cursor = origin;
    for (const {frame, samples} of chunks) {
        if (frame !== cursor) throw Error("Discontinuous capture");
        pcm.set(samples, frame - origin);
        cursor += samples.length;
    }
    const byKind = {};
    const misses = [];
    for (const {kind, frame, end} of events) {
        const start = frame - origin;
        const release = kind === "noteOff" || kind === "sustainOff";
        const held = !release || rms(pcm, start - 2 * WINDOW) >= THRESHOLD;
        const detected = !held ? null : kind === "bend" ? pitchChange(pcm, start, end - origin) :
            onset(pcm, start, end - origin, !release);
        byKind[kind] ??= [];
        if (detected == null) misses.push({kind, frame, held});
        else byKind[kind].push(detected - start);
    }
    const patchAudio = switches.map(({patch, requested, noteRequest, resetFrame, frame, end}) => {
        const reset = resetFrame - origin;
        const first = frame - origin;
        const note = noteRequest - origin;
        const quiet = onset(pcm, reset, note, false);
        const resumed = onset(pcm, note, end - origin, true);
        const beforeNoteRms = rms(pcm, note - WINDOW);
        const continuous = quiet == null && beforeNoteRms >= THRESHOLD;
        let maxStep = 0, tailPeak = 0;
        for (let i = reset; i < Math.max(reset + WINDOW * 2, first); i++)
            maxStep = Math.max(maxStep, Math.abs(pcm[i] - pcm[i - 1]));
        for (let i = Math.max(first + WINDOW * 2, reset + WINDOW * 2); i < note; i++)
            tailPeak = Math.max(tailPeak, Math.abs(pcm[i]));
        return {patch, requestToResetFrames: resetFrame - requested, silentFrames: continuous ? 0 :
            quiet == null || resumed == null ? null : resumed - quiet,
            deliberateWaitFrames: noteRequest - frame, maxStep, tailPeak, beforeNoteRms};
    });
    return {boundary: "Left channel after session gain; dispatch uses AudioContext.currentTime",
        units: "frames at 48000 Hz", thresholdLSB: 32, analysisWindowFrames: WINDOW,
        calibration, events: events.length, misses, patchAudio,
        distribution: distribution(Object.values(byKind).flat()),
        byKind: Object.fromEntries(Object.entries(byKind).map(([key, values]) => [key, distribution(values)]))};
}
