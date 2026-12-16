import assert from "node:assert/strict";
import test from "node:test";
import {BLOCK, POOL, PcmFifo} from "../web/pcm.mjs";
import {BATCH, CAPACITY, CommandQueue, valid} from "../web/protocol.mjs";
import {midi, Performance} from "../web/performance.mjs";

test("FIFO converts signed PCM exactly across arbitrary quanta and wraparound", () => {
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
            const frames = fifo.read(left, right);
            assert.equal(frames, Math.min(quantum, base.length / 2 - consumed));
            for (let i = 0; i < frames; i++, consumed++) {
                assert.equal(left[i], base[2 * consumed] / 32768);
                assert.equal(right[i], base[2 * consumed + 1] / 32768);
            }
        }
        assert.equal(recycled, POOL * 9);
        assert.equal(fifo.count, 0);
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
    const out = new P4myOutput();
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

test("bounded command queue preserves ordering, release priority and safety fallback", () => {
    const drops = [];
    let panics = 0, seq = 0;
    const queue = new CommandQueue(cmd => drops.push(cmd), () => panics++);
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
    assert.equal(panics, 1);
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
