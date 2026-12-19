import assert from "node:assert/strict";
import test from "node:test";
import {BLOCK, PROFILES, pcmProfile, sameProfile, PcmFifo} from "../web/pcm.mjs";
import {BATCH, CAPACITY, CommandQueue, ControlCoalescer, FM_ALGORITHM_PARAM_ID, valid} from "../web/protocol.mjs";
import {Samples, TimingStats} from "../web/timing.mjs";
import {Engine, applyParameterUpdate} from "../web/engine.mjs";
import {midi, Performance} from "../web/performance.mjs";

for (const profile of Object.values(PROFILES)) {
    test(`FIFO ${profile.id} converts PCM exactly across arbitrary quanta and wraparound`, () => {
        const POOL = profile.blocks;
        const base = Int16Array.from({length: BLOCK * POOL * 9 * 2}, (_, i) =>
            i < 2 ? [-32768, 32767][i] : ((i * 73) & 65535) - 32768);
        for (const quantum of [1, 64, 127, 128, 129, 255, 256, 257, 511, 1024]) {
            let recycled = 0, fed = 0, consumed = 0;
            const fifo = new PcmFifo(POOL, () => recycled++);
            while (consumed < base.length / 2) {
                while (fifo.count < POOL && fed < base.length) {
                    assert(fifo.push({pcm: base.subarray(fed, fed + BLOCK * 2)}));
                    fed += BLOCK * 2;
                }
                const left = new Float32Array(quantum), right = new Float32Array(quantum);
                const available = fifo.frames;
                const frames = fifo.read(left, right);
                assert.equal(frames, Math.min(quantum, available));
                for (let i = 0; i < frames; i++, consumed++) {
                    assert.equal(left[i], base[2 * consumed] / 32768);
                    assert.equal(right[i], base[2 * consumed + 1] / 32768);
                }
            }
            assert.equal(recycled, POOL * 9);
            assert.equal(fifo.count, 0);
        }
    });

}

test("profile negotiation validates capacities and defaults to Safe", () => {
    assert.equal(pcmProfile().id, "safe");
    assert.throws(() => pcmProfile("constructor"));
    for (const profile of Object.values(PROFILES)) {
        assert.equal(sameProfile({...profile}), profile);
        assert.throws(() => sameProfile({...profile, blocks: 9}));
    }
});

test("worklet counts underrun/rebuffer, clears generation, and fails silent on overflow", async () => {
    const messages = [];
    globalThis.sampleRate = 48000;
    globalThis.AudioWorkletProcessor = class {
        constructor() { this.port = {postMessage: msg => messages.push({...msg})}; }
    };
    globalThis.registerProcessor = () => {};
    const {P4myOutput} = await import("../web/worklet.mjs");
    const POOL = pcmProfile().blocks;
    const out = new P4myOutput({processorOptions: {profile: pcmProfile()}});
    const recycled = [];
    out.pcmPort = {postMessage: packet => recycled.push(packet)};
    const reset = epoch => out.receive({type: "reset", epoch});
    const packet = (epoch, sequence) => out.receive({epoch, sequence, pcm: new Int16Array(512).fill(32767)});
    reset(1);
    for (let i = 0; i < POOL; i++) packet(1, i);
    const render = frames => {
        const stereo = [new Float32Array(frames), new Float32Array(frames)];
        assert(out.process([], [stereo]));
        return stereo;
    };
    assert.equal(render(POOL * BLOCK + 128)[0].at(-1), 0);
    assert.equal(out.stats.underruns, 1);
    assert.equal(out.stats.missingFrames, 128);
    render(128);
    assert.equal(out.stats.missingFrames, 256);
    reset(2);
    packet(1, POOL);
    assert.equal(out.fifo.count, 0);
    assert.equal(recycled.length, POOL + 1);
    for (let i = 0; i <= POOL; i++) packet(2, i);
    assert.equal(out.stats.overruns, 1);
    assert(out.halted);
    assert.equal(render(128)[0][0], 0);
    assert(messages.some(msg => msg.type === "error"));
});

test("bounded command queue preserves ordering, release priority", () => {
    const drops = [];
    let seq = 0;
    const queue = new CommandQueue(cmd => drops.push(cmd));
    const command = (type, args) => ({type, args, seq: ++seq, epoch: 1});
    for (let i = 0; i < CAPACITY; i++) queue.push(command("bend", [0, 0, i]));
    const release = command("on", [0, 60, 0]);
    assert(queue.push(release));
    assert.equal(drops[0].seq, 1);
    const batch = queue.take();
    assert.equal(batch.length, BATCH);
    assert.deepEqual(batch.map(event => event.seq), Array.from({length: BATCH}, (_, i) => i + 2));
    assert.equal(queue.pending.at(-1), release);
    queue.clear();
    for (let i = 0; i < CAPACITY; i++) queue.push(command("off", [0, i]));
    assert(!queue.push(command("off", [1, 64])));
    assert(valid({type: "on", args: [0, 60, 0], seq: 1, epoch: 1}));
    assert(!valid({type: "on", args: [16, 60, 0], seq: 1, epoch: 1}));
    assert(!valid({type: "constructor", args: [], seq: 1, epoch: 1}));
});

test("ownership preserves original pitch across local octave changes and overlapping input", () => {
    const commands = [];
    const play = new Performance((...cmd) => commands.push(cmd));
    play.on("KeyA", 15, 60, 100);
    play.on("MIDI", 15, 60, 110);
    play.off("KeyA");
    assert.deepEqual(commands, [["on", 15, 60, 100]]);
    play.off("MIDI");
    assert.deepEqual(commands.at(-1), ["off", 15, 60]);
    play.pedal("ui", 15, true);
    play.pedal("midi", 15, true);
    play.pedal("ui", 15, false);
    assert.deepEqual(commands.at(-1), ["sustain", 15, 0, 1]);
    play.channelOff(15, true);
    assert.deepEqual(commands.at(-1), ["soundOff", 15]);
    assert.deepEqual(midi([0x92, 60, 0]), {type: "off", channel: 2, id: 60, value: 0});
    assert.deepEqual(midi([0xe3, 0, 64]), {type: "bend", channel: 3, value: 0});
    assert.equal(midi([0x90, 60]), undefined);
});

test("full MIDI queues never evict a release to admit another release", () => {
    const candidates = [
        ["off", [0, 60], "allOff", [15]],
        ["sustain", [0, 0, 0], "off", [15, 60]],
        ["on", [0, 60, 0], "soundOff", [15]],
        ["off", [0, 60], "off", [15, 60]],
        ["soundOff", [0], "panic", []]
    ];
    for (const [type, args, nextType, nextArgs] of candidates) {
        let seq = 0;
        const dropped = [];
        const queue = new CommandQueue(cmd => dropped.push(cmd));
        for (let i = 0; i < CAPACITY; i++)
            assert(queue.push({type, args: type === "panic" ? args : [i % 16, ...args.slice(1)], seq: ++seq, epoch: 1}));
        const pending = queue.pending.slice();
        const next = {type: nextType, args: nextArgs, seq: ++seq, epoch: 1};
        assert.equal(queue.push(next), false);
        assert.deepEqual(queue.pending, pending);
        assert.deepEqual(dropped, [next]);
    }
});

test("release saturation advances generation after insertion and discards old commands", () => {
    const messages = [];
    const engine = mockEngine(messages);
    const notes = new Performance((...args) => engine.command(...args));
    engine.report = type => { if (type === "reset") notes.reset(); };
    notes.on("old", 0, 60, 100);
    // Send the Note On first, leaving the next batch queued locally.
    engine.pump();
    for (let i = 0; i < CAPACITY; i++) engine.command("off", i % 16, 60);
    assert.equal(engine.command("on", 15, 60, 0), undefined);
    assert.equal(engine.recoveries, 1);
    assert.equal(engine.epoch, 2);
    assert.equal(engine.queue.pending.length, 0);
    assert.equal(notes.notes.size, 0);
    assert.equal(messages.at(-1).command.type, "panic");
    engine.panic();
    engine.patch(128);
    acknowledge(engine, messages.at(-1).command);
    assert.equal(messages.at(-1).command.type, "panic");
    acknowledge(engine, messages.at(-1).command);
    assert.equal(messages.at(-1).command.type, "load");
    acknowledge(engine, messages.at(-1).command);
    engine.session.primed = true;
    engine.confirmPlaying(engine.session);
    assert(notes.on("new", 0, 60, 100));
    engine.pump();
    // The old batch still owns its credit until the matching ACK.
    const old = messages[0].commands[0];
    acknowledge(engine, old, true);
    assert.equal(messages.at(-1).commands[0].epoch, engine.epoch);
    const current = engine.session.inFlight;
    acknowledge(engine, old, true);
    assert.equal(engine.session.inFlight, current);
    clearTimeout(engine.session.timer);
});

function mockEngine(messages) {
    const engine = new Engine(() => {});
    engine.epoch = 1;
    engine.phase = "Ativo";
    engine.session = {applied: true, primed: true, context: {state: "running", currentTime: 0},
        gain: {gain: {cancelScheduledValues() {}, setValueAtTime() {}, setTargetAtTime() {}}},
        worker: {postMessage: message => messages.push(message)}};
    return engine;
}

function acknowledge(engine, {seq, epoch}, batch = false) {
    engine.receive({type: "ack", batch, epoch, results: [{seq, epoch, status: 0}]});
}

test("timing ignores unavailable or negative clock samples", () => {
    const samples = new Samples();
    samples.add(NaN);
    samples.add(-1);
    assert.equal(samples.snapshot(), null);
    for (const value of [0, 2, 4]) samples.add(value);
    assert.deepEqual(samples.snapshot(), {count: 3, mean: 2, min: 0, max: 4});
});

test("a patch reset discards old PCM and ramps the last sample to silence", async () => {
    const {P4myOutput} = await import("../web/worklet.mjs");
    const profile = pcmProfile("performance");
    const out = new P4myOutput({processorOptions: {profile}});
    out.pcmPort = {postMessage() {}};
    const push = (epoch, sequence, value) => out.receive({epoch, sequence, pcm: new Int16Array(BLOCK * 2).fill(value)});
    const render = () => {
        const stereo = [new Float32Array(128), new Float32Array(128)];
        out.process([], [stereo]);
        return stereo[0];
    };
    out.receive({type: "reset", epoch: 1});
    push(1, 0, 8192);
    assert.equal(render()[0], 0);
    push(1, 1, 8192);
    assert.equal(render()[127], .25);
    out.receive({type: "reset", epoch: 2, transition: "load"});
    assert.equal(out.fifo.frames, 0);
    push(1, 2, 8192);
    assert.equal(out.fifo.frames, 0);
    const fade = render();
    assert(fade[0] < .25 && fade[0] > .24);
    assert.equal(fade[95], 0);
    assert.equal(fade[127], 0);
    assert.equal(out.stats.underruns, 0);
    push(2, 0, -8192);
    push(2, 1, -8192);
    const attack = render();
    assert(attack[0] < 0 && attack[0] > -.01);
    assert.equal(attack[127], -.25);
    assert.equal(out.stats.maxBuffered, profile.frames);
});
test("evicted shared Note On releases all logical owners and can be retried", () => {
    const engine = mockEngine([]);
    const play = new Performance((...args) => engine.command(...args));
    engine.report = (type, result) => { if (type === "result") play.result(result); };
    assert(play.on("local", 15, 60, 100));
    assert(play.on("midi", 15, 60, 100));
    for (let i = 0; i < CAPACITY; i++) engine.command("off", 0, i);
    assert.equal(play.notes.size, 0);
    engine.queue.take();
    assert(play.on("local", 15, 60, 100));
    assert.equal(engine.queue.pending.at(-1).type, "on");
});

test("rejected and evicted Sustain On can be retried, and stale results cannot remove new ownership", () => {
    const engine = mockEngine([]);
    const play = new Performance((...args) => engine.command(...args));
    engine.report = (type, result) => { if (type === "result") play.result(result); };
    for (let i = 0; i < CAPACITY; i++) engine.command("off", 0, i);
    play.pedal("local", 15, true);
    assert.equal(play.sustain.size, 0);
    engine.queue.take();
    play.pedal("local", 15, true);
    const old = engine.queue.pending.at(-1);
    play.pedal("MIDI", 15, true);
    for (let i = 0; i < BATCH; i++) engine.command("off", 0, i);
    assert.equal(play.sustain.size, 0);
    engine.queue.take();
    play.pedal("local", 15, true);
    play.result({...old, status: 0});
    play.result({...old, status: "Rejeitado"});
    assert.equal(play.sustain.size, 1);
    play.pedal("local", 15, false);
    assert.deepEqual(engine.queue.pending.at(-1).args, [15, 0, 0]);
});

test("MIDI channel release preserves overlapping local keys and pedal", () => {
    const commands = [];
    const play = new Performance((...cmd) => commands.push(cmd));
    play.on("local", 15, 60, 100);
    play.on("midi:15:60", 15, 60, 100);
    play.on("midi:15:61", 15, 61, 100);
    play.pedal("local", 15, true);
    play.pedal("midi-pedal:15", 15, true);
    play.channelOff(15, true, owner => owner.startsWith("midi"));
    assert.deepEqual(commands.at(-1), ["off", 15, 61]);
    assert(play.notes.has("local"));
    assert(play.sustain.has("local"));
    assert(!play.notes.has("midi:15:60"));
});
test("runtime rejection clears pending ownership while a confirmed shared note releases once", () => {
    const messages = [];
    const engine = mockEngine(messages);
    const play = new Performance((...args) => engine.command(...args));
    engine.report = (type, result) => { if (type === "result") play.result(result); };
    assert(play.on("midi", 15, 60, 100));
    assert(play.on("local", 15, 60, 100));
    engine.pump();
    const first = messages[0].commands[0];
    engine.receive({type: "ack", batch: true, epoch: first.epoch,
        results: [{seq: first.seq, epoch: first.epoch, status: 3}]});
    assert.equal(play.notes.size, 0);

    assert(play.on("midi", 15, 60, 100));
    assert(play.on("local", 15, 60, 100));
    engine.pump();
    acknowledge(engine, messages[1].commands[0], true);
    play.off("midi");
    assert.equal(engine.queue.pending.length, 0);
    play.off("local");
    assert.deepEqual(engine.queue.pending[0].args, [15, 60]);
});

test("TimingStats tracks mean, p95, p99, min and max with fixed buckets", () => {
    const stats = new TimingStats(0.1, 100);
    assert.equal(stats.snapshot(), null);
    for (let i = 1; i <= 100; i++) stats.add(i * 0.05); // 0.05..5.0 ms
    stats.add(NaN);
    stats.add(-2);
    const snap = stats.snapshot();
    assert.equal(snap.count, 100);
    assert(Math.abs(snap.min - 0.05) < 1e-9);
    assert(Math.abs(snap.max - 5.0) < 1e-9);
    assert(Math.abs(snap.mean - 2.525) < 1e-6);
    assert(snap.p95 >= 4.7 && snap.p95 <= 4.9);
    assert(snap.p99 >= 4.9 && snap.p99 <= 5.0);
    stats.reset();
    assert.equal(stats.snapshot(), null);
});

test("ControlCoalescer merges continuous edits, flushes before Note On/topology, never delays releases, and invalidates on panic/load", () => {
    const sent = [];
    const coalesced = [];
    const invalidated = [];
    let scheduled = null;
    const coalescer = new ControlCoalescer((type, ...args) => sent.push([type, ...args]), {
        schedule: fn => { scheduled = fn; return 1; },
        cancel: () => { scheduled = null; },
        onCoalesced: key => coalesced.push(key),
        onInvalidated: (key, entry, reason) => invalidated.push([key, reason])
    });
    coalescer.enqueue("edit", 0, 400);
    coalescer.enqueue("edit", 0, 800);
    coalescer.enqueue("edit", 0, 1200);
    assert.equal(coalesced.length, 2);
    assert.equal(sent.length, 0);
    // Topology edit flushes pending continuous edit first and executes immediately.
    coalescer.enqueue("edit", FM_ALGORITHM_PARAM_ID, 5);
    assert.deepEqual(sent, [["edit", 0, 1200], ["edit", 57, 5]]);
    // Note On (vel > 0) flushes pending continuous edit so the new note uses the edited value.
    coalescer.enqueue("edit", 0, 650);
    coalescer.enqueue("on", 0, 60, 100);
    assert.deepEqual(sent.slice(2), [["edit", 0, 650], ["on", 0, 60, 100]]);
    // Releases (off, on vel=0, sustain 0, allOff, soundOff) never wait behind queued continuous edits.
    coalescer.enqueue("bend", 0, 0, 100);
    coalescer.enqueue("bend", 0, 0, 200);
    coalescer.enqueue("off", 0, 60);
    coalescer.enqueue("sustain", 0, 0, 0);
    coalescer.enqueue("on", 0, 60, 0);
    assert.deepEqual(sent.slice(4), [["off", 0, 60], ["sustain", 0, 0, 0], ["on", 0, 60, 0]]);
    assert(coalescer.hasPending());
    // Panic invalidates queued continuous controls immediately.
    coalescer.enqueue("panic");
    assert.equal(coalescer.hasPending(), false);
    assert.equal(sent.at(-1)[0], "panic");
    assert.deepEqual(invalidated.at(-1), ["bend:0", "Geração invalidada"]);
    // Timer flush delivers final echo value.
    coalescer.enqueue("echo", 120, 0.3, 0.2);
    coalescer.enqueue("echo", 180, 0.4, 0.25);
    assert(scheduled);
    scheduled();
    assert.deepEqual(sent.at(-1), ["echo", 180, 0.4, 0.25]);
    // load invalidates queued edit instead of flushing it into old patch.
    coalescer.enqueue("edit", 0, 999);
    coalescer.enqueue("load", 128);
    assert.deepEqual(sent.at(-1), ["load", 128]);
    assert.equal(coalescer.hasPending(), false);
    // cancelKey removes only the targeted entry.
    coalescer.enqueue("edit", 0, 500);
    coalescer.enqueue("edit", 1, 1.2);
    assert.equal(coalescer.cancelKey("edit:0", "Substituído"), true);
    assert.equal(coalescer.hasPending(), true);
    coalescer.flush();
    assert.deepEqual(sent.at(-1), ["edit", 1, 1.2]);
});

test("applyParameterUpdate reconciles full and delta snapshots accurately", () => {
    const full = Array.from({length: 61}, (_, i) => ({original: i, applied: i, manual: i, overridden: false, options: 0}));
    const r1 = applyParameterUpdate(null, {parameterMode: "full", parameters: full});
    assert.equal(r1.snapshot.length, 61);
    assert.equal(r1.changedIndices.length, 61);
    const updated0 = {original: 0, applied: 1500, manual: 1500, overridden: true, options: 0};
    const r2 = applyParameterUpdate(r1.snapshot, {parameterMode: "delta", parameterDelta: [[0, updated0], [60, null]]});
    assert.deepEqual(r2.changedIndices, [0, 60]);
    assert.deepEqual(r2.snapshot[0], updated0);
    assert.equal(r2.snapshot[60], null);
    assert.equal(r2.snapshot[1].applied, 1);
    const r3 = applyParameterUpdate(r2.snapshot, {parameterMode: "none"});
    assert.equal(r3.changedIndices, null);
    assert.equal(r3.snapshot, r2.snapshot);
});

test("saveV2/restoreV2 RPC settles on matching ACK and rejects on generation reset", async () => {
    const messages = [];
    const engine = mockEngine(messages);
    const p1 = engine.saveV2(500);
    engine.pump();
    const cmd1 = messages.at(-1).commands[0];
    const bytes = new Uint8Array(160).fill(7);
    engine.receive({type: "ack", batch: true, epoch: cmd1.epoch, results: [{seq: cmd1.seq, epoch: cmd1.epoch, status: 0, v2Bytes: bytes}]});
    const res1 = await p1;
    assert.equal(res1.status, 0);
    assert.equal(res1.v2Bytes.byteLength, 160);
    const p2 = engine.restoreV2(bytes, 500);
    engine.panic();
    const res2 = await p2;
    assert.equal(res2.status, "Geração invalidada");
    clearTimeout(engine.session.timer);
});
