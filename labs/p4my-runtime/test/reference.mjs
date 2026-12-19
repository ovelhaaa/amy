const block = 256;

export async function compare(module, assets, fixture, encoded, profileId) {
    const {Runtime} = await import(assets + "runtime.mjs");
    const runtime = new Runtime(module);
    runtime.begin();
    const samples = [];
    const preset = new Uint8Array(runtime.profile.v2RecordBytes);
    const scratch = runtime.bytes.subarray(runtime.address, runtime.address + preset.length);
    let next = 0;
    for (let i = 0; i < fixture.blocks; i++) {
        while (fixture.events[next]?.[0] === i) {
            let [, type, ...args] = fixture.events[next++];
            if (["sustain", "bend", "mod"].includes(type)) args = [args[0], 0, args[1]];
            if (type === "saveV2") {
                runtime.check(runtime.w.p4my_save_overrides_v2(runtime.address, preset.length), type);
                preset.set(scratch);
            } else if (type === "restoreV2") {
                scratch.set(preset);
                runtime.check(runtime.w.p4my_restore_overrides_v2(runtime.address, preset.length), type);
            } else if (type === "rejectEdit") {
                const status = runtime.command({type: "edit", args});
                if (status !== args[2]) throw Error("Unexpected edit status " + status);
            } else runtime.check(runtime.command({type, args}), type);
        }
        samples.push(runtime.render().slice());
        const checks = fixture.checks?.filter(check => check[0] === i);
        if (checks?.length) {
            const state = runtime.parameterState();
            for (const [, id, expected, overridden] of checks) {
                const value = state[runtime.parameterIds.indexOf(id)];
                if (expected === null ? value !== null :
                    !value || value.overridden !== Boolean(overridden) ||
                    Math.abs(value.applied - (expected === "original" ? value.original : expected)) >= 0.001)
                    throw Error(fixture.name + " unexpected parameter " + id + " at " + i);
            }
        }
        const expected = fixture.states.find(state => state[0] === i);
        if (expected) {
            const {patch, active, sustain, oom} = runtime.state();
            if (oom || patch !== expected[1] || active !== expected[2] || sustain !== expected[3])
                throw Error(`${fixture.name} state at block ${i}`);
        }
    }
    runtime.end();

    // Use the production quantum conversion and FIFO consumer. Replace only the
    // realtime packet sender so OfflineAudioContext can pull without wall time.
    const source = `
        import {P4myOutput} from ${JSON.stringify(assets + "worklet.mjs")};
        import {pcmProfile} from ${JSON.stringify(assets + "pcm.mjs")};
        class FixtureOutput extends P4myOutput {
            constructor({processorOptions: {blocks}}) {
                const profile = pcmProfile(${JSON.stringify(profileId)});
                super({processorOptions: {profile}});
                this.blocks = blocks;
                this.index = 0;
                this.receive({type: "reset", epoch: 1});
                for (let i = 0; i < profile.blocks; i++) this.nextBlock();
            }
            nextBlock() {
                if (this.index < this.blocks.length) this.receive({
                    epoch: 1, sequence: this.index, pcm: this.blocks[this.index++]
                });
            }
            recycle() { this.nextBlock(); }
        }
        registerProcessor("fixture-output", FixtureOutput);
    `;
    const frames = fixture.blocks * block;
    const context = new OfflineAudioContext(2, frames, 48000);
    const url = URL.createObjectURL(new Blob([source], {type: "text/javascript"}));
    try {
        await context.audioWorklet.addModule(url);
    } finally {
        URL.revokeObjectURL(url);
    }
    const output = new AudioWorkletNode(context, "fixture-output", {numberOfInputs: 0, numberOfOutputs: 1,
        outputChannelCount: [2], processorOptions: {blocks: samples}});
    output.connect(context.destination);
    const audio = await context.startRendering();
    const bytes = Uint8Array.from(atob(encoded), char => char.charCodeAt(0));
    if (bytes.length !== frames * 4 || audio.length !== frames || audio.numberOfChannels !== 2)
        throw Error("PCM geometry mismatch");
    const view = new DataView(bytes.buffer);
    return [0, 1].map(channel => {
        const pcm = audio.getChannelData(channel);
        let peak = 0, referencePeak = 0, peakDifference = 0;
        let sum = 0, refSum = 0, differenceSum = 0;
        for (let i = 0; i < frames; i++) {
            const actual = pcm[i] * 32768, reference = view.getInt16(4 * i + channel * 2, true);
            peak = Math.max(peak, Math.abs(actual));
            referencePeak = Math.max(referencePeak, Math.abs(reference));
            peakDifference = Math.max(peakDifference, Math.abs(actual - reference));
            sum += actual * actual;
            refSum += reference * reference;
            differenceSum += (actual - reference) ** 2;
        }
        return {frames, peak, referencePeak, peakDifference,
            rms: Math.sqrt(sum / frames), referenceRms: Math.sqrt(refSum / frames),
            rmsDifference: Math.sqrt(differenceSum / frames)};
    });
}
