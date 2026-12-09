import assert from "node:assert/strict";
import {execFileSync} from "node:child_process";
import {mkdtempSync, readFileSync, rmSync, writeFileSync} from "node:fs";
import {tmpdir} from "node:os";
import {join, resolve} from "node:path";
import {performance} from "node:perf_hooks";

const [exe, binary, reportPath] = process.argv.slice(2);
assert(exe && binary && reportPath, "node equivalence.mjs NATIVE WASM REPORT.json");
const module = new WebAssembly.Module(readFileSync(binary));
const temporary = mkdtempSync(join(tmpdir(), "grain-compare-"));
const input = join(temporary, "input.pcm");
const output = join(temporary, "out.f32");
const script = join(temporary, "events.txt");
const report = [];

function run(pool, emitters, cubic, rate, channels, window, schedule, energy, enhanced = false) {
  const sourceFrames = 18013, sourceRate = 48000, total = rate * 8;
  const raw = new Int16Array(sourceFrames * channels);
  for (let j = 0; j < raw.length; ++j)
    raw[j] = (Math.imul(j * j + j * 173, 0x3c6ef35f) >>> 16) - 32768;
  const commands = [[0, "seed", 9876651], [0, "param", 2, 78], [0, "param", 1, 330],
    [0, "param", 3, .32], [0, "param", 5, 12], [0, "param", 6, 1.27], [0, "param", 7, .88],
    [0, "param", 8, .57], [0, "param", 9, .33], [0, "param", 10, .5], [0, "param", 11, window],
    [0, "param", 15, cubic], [0, "param", 16, schedule], [0, "param", 19, energy], [0, "param", 21, 1],
    [0, "region", 11, sourceFrames - 17]];
  for (let i = 0; i < emitters; ++i) commands.push([i * 171, "on", i, i, 57 + i * 3, 80 + i * 5]);
  commands.push([11003, "param", 20, 1], [17219, "state"], [20237, "bend", 0, 4096],
    [28817, "sustain", 0, 1], [29097, "off", 0], [30199, "state"], [30301, "param", 20, 0],
    [36899, "region", 623, 11937], [41034, "param", 17, 2], [59107, "sustain", 0, 0],
    [74127, "on", 99, 0, 72, 112], [78133, "state"], [total - 103, "state"],
    [total - 100, "panic"], [total - 20, "state"]);
  if (enhanced) commands.push([0, "param", 22, 2], [0, "param", 24, 1],
    [0, "param", 17, 4], [12801, "param", 0, .82], [29800, "bend_channel", 0, -4096]);
  else commands.push([0, "param", 22, 0], [0, "param", 23, 1]);
  commands.sort((a, b) => a[0] - b[0]);
  writeFileSync(input, Buffer.from(raw.buffer));
  writeFileSync(script, commands.map(c => c.join(" ")).join("\n"));
  const native = JSON.parse(execFileSync(resolve(exe),
    [input, output, script, rate, sourceRate, channels, 60, pool, emitters, total].map(String), {encoding: "utf8"}));
  const bytes = readFileSync(output);
  const pcm = new Float32Array(bytes.buffer, bytes.byteOffset, total * 2);
  const w = new WebAssembly.Instance(module).exports;
  w._initialize();
  assert(w.initialize(rate, pool, emitters));
  new Int16Array(w.memory.buffer, w.input_buffer(), raw.length).set(raw);
  assert(w.commit_sample(sourceFrames, sourceRate, channels, 60));
  const audio = new Float32Array(w.memory.buffer, w.render(0), 2048);
  const state = new Float64Array(w.memory.buffer, w.inspect(), w.snapshot_capacity());
  const names = {on: "note", seed: "seed", param: "param", region: "region", bend: "bend", bend_channel: "bend_channel", sustain: "sustain", off: "off", panic: "panic"};
  const times = [];
  let cursor = 0, max = 0, squared = 0, signed = 0, identical = 0, peak = 0, power = 0, occupancy = 0;
  let check = 0, frameError = 0, guardFrameError = 0;
  function advance(target) {
    while (cursor < target) {
      const n = Math.min(256, target - cursor);
      const start = performance.now();
      w.render(n);
      times.push((performance.now() - start) * 1e3);
      w.inspect();
      occupancy += state[7] * n;
      for (let i = 0; i < n * 2; ++i) {
        const delta = audio[i] - pcm[2 * cursor + i];
        max = Math.max(max, Math.abs(delta)); squared += delta * delta; signed += delta;
        identical += Number(Object.is(audio[i], pcm[2 * cursor + i]));
        peak = Math.max(peak, Math.abs(audio[i])); power += audio[i] ** 2;
      }
      cursor += n;
    }
  }
  function checkpoint() {
    w.inspect();
    const expected = native.checkpoints[check++];
    const n = 16 + state[7] * 7;
    const end = n + w.voice_stride() * state[9];
    assert.equal(end + w.diagnostics_size(), expected.length);
    assert.deepEqual([...state.slice(0, 10)], expected.slice(0, 10));
    assert.deepEqual([...state.slice(14, 16)], expected.slice(14, 16));
    assert(Math.abs(state[13] - expected[13]) <= .01, "scan position");
    for (let i = 16; i < n; i += 7) {
      assert.deepEqual([...state.slice(i + 3, i + 7)], expected.slice(i + 3, i + 7));
      for (let d = 0; d < 3; ++d) frameError = Math.max(frameError, Math.abs(state[i + d] - expected[i + d]));
    }
    for (let i = n; i < end; i += w.voice_stride()) {
      assert.deepEqual([...state.slice(i, i + 6)], expected.slice(i, i + 6));
      assert(Math.abs(state[i + 6] - expected[i + 6]) < 1e-6, 'emitter envelope');
      assert.deepEqual([...state.slice(i + 7, i + w.voice_stride())], expected.slice(i + 7, i + w.voice_stride()));
    }
    assert.deepEqual([...state.slice(end, end + 3)], expected.slice(end, end + 3));
    assert.equal(state[end + 4], expected[end + 4]);
    // The thresholded gain meter can differ near its floating-point threshold.
    guardFrameError = Math.max(guardFrameError, Math.abs(state[end + 3] - expected[end + 3]));
    assert.deepEqual([...state.slice(end + 11, end + 13)], expected.slice(end + 11));
  }
  for (const [frame, action, ...args] of commands) {
    advance(frame);
    if (action === "state") checkpoint();
    else w[names[action]](...args);
  }
  advance(total);
  checkpoint();
  const rmsError = Math.sqrt(squared / (total * 2));
  assert(frameError <= 1, "grain source error exceeds one source frame");
  assert(max <= .01 && rmsError <= .00035 && Math.abs(signed / (total * 2)) <= .00002,
    JSON.stringify({max, rmsError, signed, frameError, pool, emitters}));
  times.sort((a, b) => a - b);
  const mean = times.reduce((a, b) => a + b, 0) / times.length;
  const active = occupancy / total;
  report.push({pool, emitters, cubic, rate, channels, window, schedule, energy, enhanced, max_error: max,
    rms_error: rmsError, mean_signed_error: signed / (total * 2), bit_equal_samples: identical,
    samples: total * 2, source_frame_error: frameError, guard_frame_count_delta: guardFrameError, checkpoints: check, native: native.benchmark,
    wasm: {mean_us: mean, p95_us: times[Math.ceil(times.length * .95) - 1],
      p99_us: times[Math.ceil(times.length * .99) - 1], max_us: times.at(-1), mean_us_per_active: mean / active,
      peak, rms: Math.sqrt(power / (total * 2)), active_average: active, fired: state[1], dropped: state[3],
      saturated: state[5], linear_memory_bytes: w.memory.buffer.byteLength}});
}

try {
  for (const pool of [8, 16, 32, 64])
    for (const [emitters, cubic, rate, channels, window, schedule, energy] of
      [[1,0,44100,1,1,0,0], [4,0,48000,2,0,1,1], [4,1,48000,2,2,2,2], [8,1,48000,2,0,2,2]])
      run(pool, emitters, cubic, rate, channels, window, schedule, energy);
  for (const pool of [8, 16, 32, 64])
    run(pool, 4, Number(pool !== 8), 48000, 2, 3, 2, 3, true);
  writeFileSync(reportPath, JSON.stringify(report, null, 2) + "\n");
  console.log("PASS Native/WASM, " + report.length + " scenarios; maximum error " + Math.max(...report.map(r => r.max_error)));
} finally {
  rmSync(temporary, {recursive: true, force: true});
}
