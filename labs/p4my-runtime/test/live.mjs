const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
const verify = (condition, message) => { if (!condition) throw Error(message); };

async function wait(check, message) {
    for (let i = 0; i < 250; i++) {
        if (check()) return;
        await delay(20);
    }
    throw Error(message);
}

export async function setup(assets) {
    const {Engine, loadAssets} = await import(assets + "engine.mjs");
    const {midi} = await import(assets + "performance.mjs");
    const {CAPACITY} = await import(assets + "protocol.mjs");
    const manifest = await loadAssets();
    const duration = Number(await (await fetch("/qualification/duration")).text());
    const start = Object.assign(document.createElement("button"), {id: "qualification-start", textContent: "Qualification"});
    document.querySelector("header").append(start);

    start.onclick = async () => {
        let state, metrics, timing, result, error, queue;
        const engine = new Engine((type, value) => {
            if (type === "state") state = value;
            if (type === "metrics") metrics = value;
            if (type === "timing") timing = value;
            if (type === "error") error = value;
            if (type === "result") result = value;
            if (type === "queue") queue = value;
        });
        const active = count => wait(() => state?.active === count, `Expected ${count} active, got ${state?.active}`);
        const playing = () => wait(() => engine.accepting || error, "Audio engine startup timed out")
            .then(() => verify(!error, error));
        try {
            await engine.start(manifest, duration ? 128 : 0);
            await playing();
            const session = engine.session;
            const rate = session.context.sampleRate;
            verify(rate === 48000, "Incorrect context rate");
            const command = (...args) => engine.command(...args);
            if (duration) {
                timing = null;
                const chrono = performance.now();
                const audioStart = session.context.currentTime;
                let cycle = 0, sustained = 0;
                while (performance.now() - chrono < duration * 1000) {
                    if (cycle % 16 === 0) {
                        engine.patch(cycle % 32 === 0 ? 128 : 0);
                        await playing();
                    }
                    for (const note of [48, 52, 55, 59, 60, 64, 67, 72]) command("on", 0, note, 96);
                    command("echo", 120 + cycle % 11, 0.32, 0.3);
                    for (let step = 0; step < 4; step++) {
                        command("bend", 0, 0, (step - 2) * 640);
                        if (state.patch === 128) command("edit", 11, 1 + step * .25);
                        else command("edit", 0, 600 + step * 400);
                        await delay(70);
                    }
                    verify(state.active === 8 && state.oom === 0 && !error, `Playback failure at cycle ${cycle}: ${error || state.active}`);
                    if (metrics?.peakL > 0 && metrics.peakR > 0) sustained++;
                    command("allOff", 0);
                    if (cycle % 32 === 4) for (let i = 0; i < 300; i++) command("bend", 0, 0, i);
                    await delay(80);
                    cycle++;
                }
                const audioSeconds = session.context.currentTime - audioStart;
                const elapsedSeconds = (performance.now() - chrono) / 1000;
                const report = {audioSeconds, elapsedSeconds, cycle, sustained, rate, metrics, timing,
                    queue, state, backendLatency: session.context.baseLatency};
                console.log("Soak result", JSON.stringify(report));
                verify(audioSeconds >= 300 && sustained >= cycle * .95 && metrics.underruns === 0 && metrics.overruns === 0 &&
                    timing.memory === manifest.memoryBytes && state.oom === 0 && !error,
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
            await engine.start(manifest, 128);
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
            await engine.stop();
            window.qualificationError = error.stack;
        }
    };
}
