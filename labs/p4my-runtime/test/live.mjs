const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
const verify = (condition, message) => { if (!condition) throw Error(message); };

async function wait(check, message) {
    for (let i = 0; i < 250; i++) {
        if (check()) return;
        await delay(20);
    }
    throw Error(message);
}

export async function setup(assets, options = {}) {
    const {duration = 0, profile = "safe", scenario = "mixed", family = "both", pressure = 300,
        contention = false, responseCycles = 0, velocity = 56, gainTrace = false} = options;
    const {Engine, loadAssets} = await import(assets + "engine.mjs");
    const {midi} = await import(assets + "performance.mjs");
    const {CAPACITY} = await import(assets + "protocol.mjs");
    const manifest = await loadAssets();
    const start = Object.assign(document.createElement("button"), {id: "qualification-start", textContent: "Qualification"});
    document.querySelector("header").append(start);

    start.onclick = async () => {
        let state, metrics, timing, result, error, queue, background, backgroundURL;
        const transitions = [];
        const clippingByPatch = {};
        let countedClips = 0;
        const observedPeak = [0, 0];
        const appliedEvents = [];
        const patchFor = cycle => family === "juno" ? 0 : family === "fm" ? 128 : cycle % 32 === 0 ? 128 : 0;
        const engine = new Engine((type, value) => {
            if (type === "state") {
                if (value.clipped > countedClips) {
                    const patch = value.patchRevision !== state?.patchRevision || value.patch !== state?.patch ?
                        "transition" : value.patch;
                    clippingByPatch[patch] = (clippingByPatch[patch] ?? 0) + value.clipped - countedClips;
                }
                countedClips = value.clipped;
                state = value;
            }
            if (type === "metrics") {
                metrics = value;
                observedPeak[0] = Math.max(observedPeak[0], metrics.peakL);
                observedPeak[1] = Math.max(observedPeak[1], metrics.peakR);
            }
            if (type === "timing") timing = value;
            if (type === "error") error = value;
            if (type === "result") {
                if (value.applied) appliedEvents.push(value.applied);
                result = value;
            }
            if (type === "queue") queue = value;
            if (type === "transition") transitions.push(value);
        });
        const active = count => wait(() => state?.active === count, `Expected ${count} active, got ${state?.active}`);
        const playing = () => wait(() => engine.accepting || error, "Audio engine startup timed out")
            .then(() => verify(!error, error));
        try {
            await engine.start(manifest, duration ? patchFor(0) : 0, profile, {trace: gainTrace});
            await playing();
            const session = engine.session;
            const rate = session.context.sampleRate;
            verify(rate === 48000, "Incorrect context rate");
            const command = (...args) => engine.command(...args);
            if (contention) {
                // Repeatable background CPU load. Yield between 4 ms bursts.
                const script = `function burst() {
                    const end = performance.now() + 4;
                    while (performance.now() < end) {}
                    setTimeout(burst, 8);
                } burst();`;
                backgroundURL = URL.createObjectURL(new Blob([script], {type: "text/javascript"}));
                background = new Worker(backgroundURL);
            }
            if (responseCycles) {
                const {measureResponse} = await import("./response.mjs");
                const response = await measureResponse(engine, assets, responseCycles, playing);
                const report = {response, metrics, timing, queue, state, config: session.profile, transitions,
                    sampleRate: rate, baseLatency: session.context.baseLatency, outputLatency: session.context.outputLatency};
                window.qualificationReport = report;
                verify(response.misses.length === 0, `Undetected digital responses: ${response.misses.length}`);
                verify(metrics?.underruns === 0 && metrics.missingFrames === 0 && metrics.overruns === 0 &&
                    state.oom === 0, "Digital response transport stability gate");
                await engine.stop();
                window.qualificationDone = report;
                return;
            }
            if (duration) {
                timing = null;
                const chrono = performance.now();
                const audioStart = session.context.currentTime;
                let cycle = 0, sustained = 0;
                while (performance.now() - chrono < duration * 1000) {
                    if ((scenario === "mixed" && cycle % 16 === 0) || scenario === "patch") {
                        engine.patch(patchFor(scenario === "patch" ? cycle * 16 : cycle));
                        await playing();
                    }
                    command("on", 0, 60, velocity);
                    await active(1);
                    command("off", 0, 60);
                    for (const note of [48, 52, 55, 59, 60, 64, 67, 72]) command("on", 0, note, velocity);
                    if (scenario !== "basic") command("echo", 120 + cycle % 11, 0.32, 0.3);
                    for (let step = 0; step < 4; step++) {
                        if (scenario !== "basic") {
                            command("bend", 0, 0, (step - 2) * 640);
                            if (state.patch === 128) {
                                command("edit", 11, 1 + step * .25);
                                command("edit", 5, 40 + step * 5);
                            } else command("edit", 0, 600 + step * 400);
                        }
                        if (scenario === "mixed" && cycle % 8 === 3 && step === 1) {
                            command("sustain", 0, 0, 1);
                            command("off", 0, 72);
                        }
                        await delay(70);
                    }
                    verify(state.active === 8 && state.oom === 0 && !error, `Playback failure at cycle ${cycle}: ${error || state.active}`);
                    if (metrics?.peakL > 0 && metrics.peakR > 0) sustained++;
                    if (scenario === "patch" || (scenario === "mixed" && cycle % 16 === 7)) {
                        engine.patch(patchFor((cycle + 1) * 16));
                        engine.patch(patchFor((cycle + 2) * 16));
                        await playing();
                        await active(0);
                    } else {
                        command("sustain", 0, 0, 0);
                        command("allOff", 0);
                    }
                    if (scenario === "pressure" || (scenario === "mixed" && cycle % 32 === 4))
                        for (let i = 0; i < pressure; i++) command("bend", i % 16, 0, i % 8192);
                    await delay(80);
                    cycle++;
                }
                const previousMetrics = metrics;
                await wait(() => metrics !== previousMetrics, "No final audio metrics");
                const audioSeconds = session.context.currentTime - audioStart;
                const elapsedSeconds = (performance.now() - chrono) / 1000;
                const report = {audioSeconds, elapsedSeconds, cycle, sustained, rate, observedPeak, metrics, timing,
                    comm: engine.getCommunicationMetrics(),
                    queue, state, clippingByPatch, config: session.profile, quantum: metrics?.quantum, transitions,
                    baseLatency: session.context.baseLatency, outputLatency: session.context.outputLatency};
                if (gainTrace) {
                    const frames = timing.timing.blocks;
                    window.gainTrace = {blocks: frames, events: appliedEvents.filter(([block]) => block < frames)};
                }
                window.qualificationReport = report;
                verify(audioSeconds >= (duration >= 300 ? 300 : duration * .90) && sustained >= cycle * .95 &&
                    metrics.underruns === 0 && metrics.missingFrames === 0 && metrics.overruns === 0 &&
                    timing.memory === manifest.memoryBytes && state.oom === 0 && state.clipped === 0 && !error,
                    "Soak stability gate");
                await engine.stop();
                window.qualificationDone = report;
                return;
            }

            const original = state.effective[0];
            command("on", 0, 60, 100);
            await active(1);
            await wait(() => metrics?.peakL > 0.003 && metrics?.peakR > 0.003, "No stereo Juno PCM");
            const junoPeaks = [metrics.peakL, metrics.peakR];
            command("edit", 0, 1500);
            await wait(() => state.effective[0] === 1500, "No cutoff read-back");
            command("clear", 0);
            await wait(() => state.effective[0] === original, "Original cutoff was not restored");
            command("sustain", 0, 0, 1);
            command("off", 0, 60);
            await wait(() => state.sustain && state.active === 1, "Sustain did not hold");
            command("sustain", 0, 0, 0);
            await active(0);
            engine.patch(128);
            await playing();
            verify(state.patch === 128, "FM not loaded");
            const noteOn = midi(Uint8Array.of(0x90, 60, 100));
            verify(noteOn.type === "on", "Injected MIDI Note On");
            for (const note of [48, 52, 55, 59, 60, 64, 67, 72]) command(noteOn.type, noteOn.channel, note, noteOn.value);
            await active(8);
            command("edit", 11, 3.5);
            command("edit", 5, 45);
            command("echo", 120, .55, .5);
            command("bend", 0, 0, 2048);
            await wait(() => state.effective[2] === 3.5 && state.effective[1] === 45 &&
                Math.abs(state.echo[0] - 120) < 1 && state.echo[2] === .5, "No FM/echo read-back");
            verify(metrics.peakL > 0 && metrics.peakR > 0, "No FM stereo PCM");
            const old = engine.epoch;
            await session.context.suspend();
            command("on", 0, 117, 100);
            command("off", 0, 60);
            await wait(() => engine.epoch > old && state.active === 0 && !state.sustain, "Suspend panic failed");
            await session.context.resume();
            await playing();
            verify(engine.session === session, "Duplicate runtime when resuming");
            session.worker.postMessage({type: "batch", commands: [{epoch: old, seq: 100000,
                type: "on", args: [0, 60, 100]}]});
            await wait(() => timing?.rejected >= 1, "Old note was not rejected");
            await active(0);
            command("on", 0, 61, 100);
            await active(1);
            for (let i = 0; i < 300; i++) command("bend", 0, 0, i);
            command("off", 0, 61);
            await active(0);
            verify(queue.dropped > 0, "Pressure gate did not drop continuous controls");
            // Fill every slot with releases across all channels. Recovery must
            // clear voices and latched sustain even if the final release is lost.
            command("sustain", 0, 0, 1);
            const chord = [48, 52, 55, 59, 60, 64, 67, 72];
            for (const note of chord) command("on", 0, note, 96);
            await active(8);
            for (let i = 0; i < CAPACITY; i++) command("off", i % 16, chord[i % chord.length]);
            command("allOff", 15);
            await playing();
            verify(queue.recoveries === 1 && state.active === 0 && !state.sustain, "Release recovery left held notes");
            engine.patch(0);
            engine.panic();
            engine.patch(128);
            await playing();
            verify(state.patch === 128 && state.active === 0 && !state.sustain, "Panic lost during patch change");
            command("on", 0, 61, 100);
            await active(1);
            command("on", 0, 61, 0);
            await active(0);
            command("edit", 11, 3.5);
            await wait(() => state.effective[2] === 3.5, "No FM read-back after recovery");
            command("edit", 11, 4000);
            await wait(() => result?.status === "Valor fora do domínio", "Invalid edit not rejected");
            verify(state.effective[2] === 3.5, "Rejected edit changed read-back");
            const beforeFault = {timing, metrics, rate, junoPeaks};
            const releaseAudioDevice = session.context.close.bind(session.context);
            session.context.close = () => new Promise(() => {});
            session.node.dispatchEvent(new Event("processorerror"));
            await wait(() => error && !engine.session && !engine.closing, "Output failure did not close")
                .catch(failure => {
                    throw Error(`${failure.message} (${engine.phase}; context ${session.context.state}; ` +
                        `session=${Boolean(engine.session)}; closing=${Boolean(engine.closing)}; error=${error})`);
                });
            await releaseAudioDevice();
            error = null;
            await engine.start(manifest, 128, profile);
            await playing();
            await active(0);
            const zero = midi(Uint8Array.of(0x90, 60, 0));
            command("on", 0, 60, 100);
            await active(1);
            command(zero.type, zero.channel, zero.id);
            await active(0);
            engine.panic();
            await playing();
            await engine.stop();
            window.qualificationDone = beforeFault;
        } catch (error) {
            window.qualificationReport ??= {metrics, timing, state, queue, config: engine.session?.profile, transitions};
            await engine.stop();
            window.qualificationError = error.stack;
        } finally {
            background?.terminate();
            if (backgroundURL) URL.revokeObjectURL(backgroundURL);
        }
    };
}
