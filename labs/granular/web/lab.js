import {demoSample, encodeWav, readWav} from "./wave.js";
import {decodeMidi, smk25} from "./midi.mjs";
import {zipFiles} from "./zip.mjs";

const $ = id => document.getElementById(id);
const status = message => $("status").textContent = message;
const presetResponse = await fetch("./presets.json");
const presets = await presetResponse.json();
const build = await fetch("./build.json").then(response => response.json()).catch(() => ({dsp: "unknown"}));
const definitions = [
  ["Position",0,1,.001,.35,"%"], ["Size",5,500,1,105,"ms"], ["Density",.5,80,.1,21,"/s"],
  ["Spray",0,1,.01,.08,"%"], ["Pitch",-24,24,.1,0,"st"], ["Pitch Spread",0,12,.01,.13,"st"],
  ["Scan",-2,2,.01,.06,"×"], ["Stereo Spread",0,1,.01,.8,"%"], ["Jitter",0,1,.01,.15,"%"],
  ["Reverse Probability",0,1,.01,0,"%"], ["Size Spread",0,1,.01,.1,"%"], ["Texture",["Hann","Triangular","Trapezoidal","Pluck"],0],
  ["Attack",1,2000,1,35,"ms"], ["Release",1,3000,1,300,"ms"], ["Gain",0,1,.01,.65,"%"],
  ["Interpolação",["Linear","Hermite"],0], ["Scheduler",["Regular","Random","Jitter"],2],
  ["Bordas",["Wrap","Clamp","Reflect","Fade","Smooth Wrap"],0], ["Dispersão de pitch",["Contínua","Semitons","Oitavas","Quinta/Oitava","Uníssono","Quintas"],0],
  ["Compensação",["Fixa","Estimada","Medida","Dinâmica"],3], ["Freeze",["Off","On"],0],
  ["Distribuição",["Uniforme","Triangular","Central"],0],
  ["Pool",["Quota G3","Adaptativo","Adaptativo com reserva"],2],
  ["Position",["Absoluto","Offset G3 / Freeze rígido"],0],
  ["Modo de pitch",["Latch","Contínuo"],0]
];
const values = definitions.map(def => Array.isArray(def[1]) ? def[2] : def[4]);
const defaults = values.slice(), controls = [];
const held = new Map(), sustained = new Map(), devices = new Map(), local = {source: 0};
const pickup = new Map(), errors = [];
let nextSource = 0, nextNote = 0, capture, latest, takeSession, takeName, recordingName, reference, pairs = [];
const maxHistory = 8192;
let recordingStart;
const recordTypes = new Set(["note", "off", "bend_channel", "params", "region", "seed", "panic"]);
const reportError = error => {
  const message = String(error?.message ?? error);
  if (errors.length === 64) errors.shift();
  errors.push(message);
  status(message);
};
const canvas = $("wave"), painter = canvas.getContext("2d");
const fetchModule = () => WebAssembly.compileStreaming(fetch("./grain.wasm"));
let context, node, modulePromise, changing = false, busy = false, hold = false, take, recording = false;
let sample, waveform, stats, serial = 0, upload, pendingStats = false, midiAccess;

function captureEvent(type, fields) {
  if (!capture) return;
  if (capture.events.length < maxHistory)
    capture.events.push({ms: +(performance.now() - capture.started).toFixed(3), type, ...fields});
  else ++capture.omitted;
}
function send(type, fields = {}, transfer = []) {
  if (node && recordTypes.has(type)) captureEvent(type, fields);
  node?.port.postMessage({type, ...fields}, transfer);
}
function parameters(ids = values.map((_, id) => id)) {
  send("params", {values: ids.map(id => [id, values[id]])});
}

function showControl(id) {
  const def = definitions[id], value = values[id];
  if (id === 20) {
    $("freeze").setAttribute("aria-pressed", Boolean(value));
    $("freeze-state").textContent = value ? "FREEZE" : "";
    return;
  }
  const {input, dial, output} = controls[id];
  if (id === 1) input.value = Math.log(value / 5) / Math.log(100) * 1000;
  else input.value = value;
  if (!dial) return;
  const [, min, max,, , unit] = def;
  const normalized = id === 1 ? Number(input.value) / 1000 : (value - min) / (max - min);
  dial.style.setProperty("--angle", (-135 + normalized * 270) + "deg");
  output.textContent = unit === "%" ? Math.round(value * 100) + "%" : Number(value.toFixed(3)) + " " + unit;
  input.setAttribute("aria-valuetext", output.textContent);
}

definitions.forEach((def, id) => {
  if (id === 20) return;
  const label = document.createElement("label");
  label.className = "knob";
  label.textContent = def[0];
  const options = Array.isArray(def[1]);
  const input = document.createElement(options ? "select" : "input");
  let dial, output;
  if (options) def[1].forEach((title, index) => input.add(new Option(title, index)));
  else {
    input.type = "range";
    [input.min, input.max, input.step] = id === 1 ? [0, 1000, 1] : def.slice(1, 4);
    dial = document.createElement("span");
    dial.className = "dial";
    dial.setAttribute("aria-hidden", "true");
    output = document.createElement("output");
    label.append(dial, output);
  }
  input.addEventListener("input", () => setControl(id, id === 1 ? 5 * 100 ** (Number(input.value) / 1000) : Number(input.value)));
  label.append(input);
  const main = [0, 1, 2, 3, 5, 6, 7, 11].includes(id);
  label.title = ({
    0: "Centro dos novos grãos na região selecionada",
    2: "Disparos solicitados por segundo, por nota",
    3: "Dispersão dos pontos de leitura em torno do centro",
    6: "Movimento automático do centro, independente de Pitch",
    11: "Forma do envelope de cada grão",
    22: "Divisão do pool e reserva para ataques de novas notas"
  })[id] ?? def[0];
  $(main ? "primary-controls" : "extra-controls").append(label);
  controls[id] = {input, dial, output};
  showControl(id);
});

function setControl(id, number, publish = true) {
  if (!Number.isInteger(id) || !Number.isFinite(number) || !definitions[id]) return;
  const def = definitions[id];
  values[id] = Array.isArray(def[1]) ? Math.min(def[1].length - 1, Math.max(0, Math.trunc(number))) :
    Math.max(def[1], Math.min(def[2], number));
  showControl(id);
  if (publish) {
    if (id === 0 || id === 3) draw();
    parameters([id]);
  }
}
function range() {
  const begin = Math.floor(Number($("region-start").value) / 1000 * Math.max(0, sample.frames - 1));
  const end = 1 + Math.floor(Number($("region-end").value) / 1000 * Math.max(0, sample.frames - 1));
  return {begin, end: Math.max(begin + 1, end)};
}
function regionChanged() {
  if (sample && !busy) send("region", range());
  draw();
}
["region-start", "region-end"].forEach(id => $(id).addEventListener("input", () => {
  const start = $("region-start"), end = $("region-end");
  if (+start.value > +end.value) (id === start.id ? end : start).value = $(id).value;
  regionChanged();
}));

function prepare(next) {
  sample = next;
  $("sample-name").textContent = next.name + " · " + next.rate / 1000 + " kHz · " + (next.channels === 2 ? "estéreo" : "mono");
  waveform = new Float32Array(1200);
  for (let i = 0; i < waveform.length / 2; ++i) {
    const from = Math.floor(i * next.frames / 600), end = Math.floor((i + 1) * next.frames / 600);
    let low = 32767, high = -32768;
    for (let f = from; f < Math.max(from + 1, end); ++f)
      for (let ch = 0; ch < next.channels; ++ch) {
        const value = next.pcm[f * next.channels + ch];
        low = Math.min(low, value); high = Math.max(high, value);
      }
    waveform[i * 2] = low / 32768; waveform[i * 2 + 1] = high / 32768;
  }
  stats = latest = undefined;
  draw();
}

function draw() {
  if (!painter || !sample) return;
  const scale = window.devicePixelRatio || 1;
  const w = Math.round(canvas.clientWidth * scale), h = Math.round(canvas.clientHeight * scale);
  if (canvas.width !== w || canvas.height !== h) {canvas.width = w; canvas.height = h;}
  painter.clearRect(0, 0, w, h);
  if (!$("visual").checked || !waveform) return;
  const {begin, end} = range(), x = pos => pos / sample.frames * w;
  painter.fillStyle = "#37332b"; painter.fillRect(x(begin), 0, x(end - begin), h);
  painter.strokeStyle = "#9e9b89"; painter.beginPath();
  for (let i = 0; i < 600; ++i) {
    const col = i / 600 * w;
    painter.moveTo(col, h * (.5 - .44 * waveform[i * 2]));
    painter.lineTo(col, h * (.5 - .44 * waveform[i * 2 + 1]));
  }
  painter.stroke();
  const requested = begin + values[0] * (end - begin - 1);
  painter.setLineDash([4 * scale, 4 * scale]);
  painter.strokeStyle = "#c4baaa"; painter.beginPath();
  painter.moveTo(x(requested), 0); painter.lineTo(x(requested), h); painter.stroke();
  painter.setLineDash([]);
  if (!stats) return;
  const spread = values[3] * (end - begin - 1), center = stats[13];
  const length = end - begin;
  painter.fillStyle = "#f8834420";
  for (const shift of [-length, 0, length]) {
    const lo = Math.max(begin, center - spread + shift), hi = Math.min(end, center + spread + shift);
    if (hi > lo) painter.fillRect(x(lo), 0, x(hi - lo), h);
  }
  painter.strokeStyle = "#f88344"; painter.beginPath();
  painter.moveTo(x(stats[13]), 0); painter.lineTo(x(stats[13]), h); painter.stroke();
  for (let i = 16; i < stats.length; i += 7) {
    const [start, cursor, length, direction, age, duration, emitter] = stats.subarray(i, i + 7);
    const y = (.12 + .105 * emitter) * h;
    painter.strokeStyle = direction < 0 ? "#ffc577" : "#f88344";
    painter.globalAlpha = .35 + .65 * Math.sin(Math.PI * age / duration);
    painter.beginPath();
    painter.moveTo(x(start), y);
    painter.lineTo(x(Math.min(sample.frames, Math.max(0, start + length * direction))), y);
    painter.stroke();
    painter.fillStyle = painter.strokeStyle;
    painter.fillRect(x(cursor) - 2, y - 5, 4, 10);
  }
  painter.globalAlpha = 1;
}
new ResizeObserver(draw).observe(canvas);
$("visual").addEventListener("change", draw);

function sendChunk(offset) {
  const {id, next} = upload;
  if (offset < next.pcm.length) {
    const pcm = next.pcm.slice(offset, offset + 8192);
    send("chunk", {id, offset, pcm}, [pcm.buffer]);
  } else send("commit", {id});
}

function transfer(next) {
  if (recording || capture) {status("Encerre a gravação e a captura antes de trocar a fonte."); return;}
  if (!node) {prepare(next); return;}
  panic();
  busy = true;
  const id = ++serial;
  upload = {id, next};
  send("begin", {id, frames: next.frames, rate: next.rate, channels: next.channels, root: +$("root").value});
  sendChunk(0);
  status("Transferindo PCM…");
}

function handle(event) {
  const msg = event.data;
  if (msg.type === "chunk" && msg.id === upload?.id) sendChunk(msg.offset);
  else if (msg.type === "sample" && msg.id === upload?.id) {
    if (msg.ok) prepare(upload.next);
    upload = null;
    busy = false;
    regionChanged();
    if (msg.ok) status("Áudio ativo · " + context.sampleRate / 1000 + " kHz");
    else reportError("Falha ao carregar fonte");
  } else if (msg.type === "note" && !msg.accepted) {
    for (const notes of [held, sustained])
      for (const [key, value] of notes) if (value.id === msg.id) notes.delete(key);
  } else if (msg.type === "stats") {
    pendingStats = false;
    if (busy) return;
    stats = msg.stats;
    const [capacityDrops, fairnessDrops, grainFrames, guardFrames, eligible, firstGrain, firstAudible,
      guard, minimumGuard, estimated, observed, density, allocation] = msg.diagnostics;
    latest = {
      frames: stats[0], fired: stats[1], ended: stats[2], dropped: stats[3], clippedSamples: stats[4],
      capacityDrops, fairnessDrops, rejectedNotes: stats[6], activeGrains: stats[7], peakGrains: stats[8],
      capacity: stats[14], eligible, peak: stats[10], rmsSmoothed: Math.sqrt(stats[11]),
      requestedHz: density * eligible, effectiveHz: msg.rate,
      theoreticalGrains: density * values[1] * .001 * eligible,
      poolUtilization: stats[0] ? grainFrames / stats[0] / stats[14] : 0,
      compensation: stats[12], guard, minimumGuard, guardFrames, estimated, observed, allocation,
      firstGrainMaxMs: firstGrain * 1000 / context.sampleRate,
      firstContributionMaxMs: firstAudible * 1000 / context.sampleRate, quantum: msg.quantum,
      voices: msg.voices.map(([id, slot, midi, channel, stage, held, envelope, bend, grains, fired,
          grainFrames, ageFrames, firstGrain, firstContribution, audible]) => ({
        id, slot, midi, channel, stage, held: !!held, envelope, bend, grains, fired,
        averageGrains: ageFrames ? grainFrames / ageFrames : 0,
        firstGrainMs: fired ? firstGrain * 1000 / context.sampleRate : null,
        firstContributionMs: audible ? firstContribution * 1000 / context.sampleRate : null
      }))
    };
    const sounding = new Set(latest.voices.map(voice => voice.midi));
    for (const key of $("keys").children) key.classList.toggle("pressed", sounding.has(+key.dataset.note));
    $("diagnostics").textContent =
      `Solicitada / efetiva: ${latest.requestedHz.toFixed(1)} / ${msg.rate.toFixed(1)} grãos/s · ` +
      `sobreposição teórica: ${latest.theoreticalGrains.toFixed(1)} · utilização média: ${(latest.poolUtilization * 100).toFixed(0)}%
` +
      `Descartes por capacidade / justiça: ${capacityDrops} / ${fairnessDrops} · clipes: ${latest.clippedSamples}
` +
      `Pico / RMS: ${latest.peak.toFixed(3)} / ${latest.rmsSmoothed.toFixed(3)} FS · ` +
      `compensação / guard: ${latest.compensation.toFixed(3)} / ${guard.toFixed(3)} · ` +
      `redução máx.: ${(-20 * Math.log10(minimumGuard)).toFixed(1)} dB
` +
      `Primeiro grão / contribuição máxima: ${latest.firstGrainMaxMs.toFixed(2)} / ${latest.firstContributionMaxMs.toFixed(2)} ms
` +
      latest.voices.map(v => `MIDI ${v.midi} · bend ${v.bend.toFixed(2)} st · ${v.grains} grãos · ${v.fired} disparos · ${v.held ? "tecla" : v.stage === 4 ? "release" : "pedal/hold"}`).join("\n");
    $("level").value = msg.peak;
    $("grains").textContent = stats[7] + " / " + stats[14] + " grãos";
    $("voices").textContent = stats[9] + " emitters";
    $("drops").textContent = stats[3] + " descartes";
    $("fires").textContent = msg.rate.toFixed(1) + " grãos/s";
    if (msg.full && recording) finishTake();
    draw();
  } else if (msg.type === "take") {
    take = encodeWav(msg.pcm, msg.count, context.sampleRate);
    $("wav").disabled = $("bundle").disabled = msg.count === 0;
    takeName = recordingName;
    takeSession = evaluation({start: recordingStart, frames: msg.count / 2, channels: 2, rate: context.sampleRate, name: takeName});
    recording = false;
    lockSourceControls();
    $("record").textContent = "Gravar saída";
  }
}
setInterval(() => {
  if (node && !pendingStats) {pendingStats = true; send("stats");}
}, 100);

async function start() {
  if (changing) return;
  changing = true;
  try {
    if (!window.AudioContext) throw Error("AudioContext indisponível.");
    context ??= new AudioContext({latencyHint: "interactive"});
    await context.resume();
    modulePromise ??= Promise.all([fetchModule(), context.audioWorklet.addModule("./processor.js")]);
    const [module] = await modulePromise;
    const previous = node;
    node = new AudioWorkletNode(context, "p4my-granular", {numberOfInputs: 0, numberOfOutputs: 1,
      outputChannelCount: [2], processorOptions: {module, pool: +$("pool").value, emitters: +$("emitters").value}});
    if (previous) {
      previous.disconnect();
      previous.port.close();
    }
    node.port.onmessage = handle;
    node.onprocessorerror = () => {
      pendingStats = false;
      recording = false;
      lockSourceControls();
      $("record").textContent = "Gravar saída";
      reportError("Falha no processador de áudio");
    };
    node.connect(context.destination);
    pendingStats = false;
    parameters();
    send("seed", {value: +$("seed").value});
    transfer(sample);
    $("start").textContent = "Reiniciar áudio";
  } catch (error) {
    modulePromise = null;
    reportError(error);
  } finally {changing = false;}
}

function note(key, pitch, velocity, channel = 0, device = local) {
  if (!node || busy || changing || reference || held.has(key)) return;
  const previous = sustained.get(key);
  if (previous) send("off", {id: previous.id, hold: false});
  sustained.delete(key);
  const id = ++nextNote >>> 0;
  held.set(key, {id, channel, device});
  send("note", {id, pitch, velocity, channel, source: device.source, bend: device.bend?.[channel] ?? 0});
}
function off(key) {
  const voice = held.get(key);
  if (!voice) return;
  const retain = hold || !!voice.device.pedal?.[voice.channel];
  send("off", {id: voice.id, hold: retain});
  held.delete(key);
  if (retain) sustained.set(key, voice);
}
function releasePedalNotes() {
  for (const [key, voice] of sustained) {
    if (hold || voice.device.pedal?.[voice.channel]) continue;
    send("off", {id: voice.id, hold: false});
    sustained.delete(key);
  }
}
function sustain(down) {
  hold = down;
  captureEvent("hold", {down});
  $("hold").setAttribute("aria-pressed", hold);
  releasePedalNotes();
}
function panic() {
  send("panic");
  held.clear();
  sustained.clear();
  for (const device of devices.values()) {
    device.bend.fill(0);
    device.pedal.fill(0);
  }
  sustain(false);
  $("keys").querySelectorAll(".pressed").forEach(key => key.classList.remove("pressed"));
}
function finishTake() {
  if ($("record").textContent === "Finalizando…") return;
  send("finish");
  $("record").textContent = "Finalizando…";
}
function lockSourceControls() {
  for (const id of ["start", "pool", "emitters", "file", "root", "demo", "import"])
    $(id).disabled = recording || !!capture;
}
function rebuild() {
  stopReference();
  if (recording || capture) {status("Encerre a gravação e a captura antes de reiniciar."); return;}
  if (node) start();
}
function download(blob, name) {
  const url = URL.createObjectURL(blob);
  const link = document.createElement("a");
  link.href = url; link.download = name; link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
async function useDemo() {
  const kind = $("demo").value;
  const name = $("demo").selectedOptions[0].textContent;
  if (!kind.startsWith("fixture:")) {transfer(demoSample(kind, name)); return;}
  try {
    const path = "./fixtures/" + encodeURIComponent(kind.slice(8));
    const response = await fetch(path);
    if (!response.ok) throw Error("Fixture indisponível");
    const pcm = await response.arrayBuffer();
    if ($("demo").value === kind) transfer(readWav(pcm, name));
  } catch (error) {reportError(error);}
}

async function listFixtures() {
  try {
    const response = await fetch("./fixtures/manifest.json");
    if (!response.ok) return;
    const manifest = await response.json();
    const group = document.createElement("optgroup");
    group.label = "Fixtures de saída";
    for (const item of manifest)
      group.append(new Option(item.output, "fixture:" + item.output));
    $("demo").append(group);
    $("fixture-manifest").hidden = false;
    const groups = Map.groupBy(manifest.filter(item => item.pair), item => item.pair);
    pairs = [...groups.entries()].filter(([, items]) => items.length >= 2);
    for (const [i, [name]] of pairs.entries()) $("ab-case").add(new Option(name, i));
    $("ab").hidden = !pairs.length;
    updatePair();
  } catch { /* A build without the optional fixtures uses only the embedded demos. */ }
}
function loadPreset(index) {
  const preset = presets[index];
  if (!preset) return;
  values.forEach((_, id) => setControl(id, preset.parameters[id] ?? defaults[id], false));
  pickup.clear();
  parameters();
  $("preset").title = `${preset.intent ?? ""} · Pool recomendado ${preset.pool} · Fonte ${preset.reference ?? "—"} · Pressão ${preset.risk ?? "—"}`;
}
for (const [category, entries] of Map.groupBy(presets, preset => preset.category ?? "G3")) {
  const group = document.createElement("optgroup");
  group.label = category;
  for (const preset of entries) group.append(new Option(preset.name, presets.indexOf(preset)));
  $("preset").append(group);
}
$("preset").addEventListener("change", () => loadPreset(+$("preset").value));
$("demo").addEventListener("change", useDemo);
$("start").addEventListener("click", () => node ? rebuild() : start());
$("root").addEventListener("change", () => {
  $("root").value = Math.min(127, Math.max(0, Math.trunc(Number($("root").value) || 0)));
  if (sample) transfer(sample);
});
$("pool").addEventListener("change", rebuild);
$("emitters").addEventListener("change", rebuild);
$("seed").addEventListener("change", () => {
  $("seed").value = Math.min(4294967295, Math.max(0, Math.trunc(Number($("seed").value) || 0)));
  send("seed", {value: +$("seed").value});
});
$("file").addEventListener("change", async () => {
  try {
    const file = $("file").files[0];
    if (!file) return;
    if (file.size > 16_000_000) throw Error("WAV acima do limite do laboratório.");
    transfer(readWav(await file.arrayBuffer(), file.name));
  } catch (error) {reportError(error);}
  finally {$("file").value = "";}
});
$("play").onclick = () => note(12000, +$("root").value, 110);
$("stop").onclick = () => {
  for (const notes of [held, sustained]) {
    for (const voice of notes.values()) send("off", {id: voice.id, hold: false});
    notes.clear();
  }
  sustain(false);
};
$("panic").onclick = panic;
$("hold").onclick = () => sustain(!hold);
$("freeze").onclick = () => setControl(20, 1 - values[20]);
$("record").onclick = () => {
  if (!node || busy || reference) {status("Ative o áudio e encerre a comparação para gravar."); return;}
  if (recording) {finishTake(); return;}
  const buffer = new Float32Array(context.sampleRate * 2 * 60);
  send("record", {buffer}, [buffer.buffer]);
  recording = true;
  lockSourceControls();
  recordingStart = {preset: settings(), frameSnapshot: latest?.frames ?? null,
    captureMs: capture ? +(performance.now() - capture.started).toFixed(3) : null};
  recordingName = "p4my-grain-" + new Date().toISOString().replaceAll(":", "-");
  $("record").textContent = "Encerrar gravação";
};
$("wav").onclick = () => {if (take) download(take, takeName + ".wav");};

function settings() {
  return {schema: "p4my-grain-preset", version: 2, source: sample?.name, preset: $("preset").selectedOptions[0].textContent,
    seed: +$("seed").value, pool: +$("pool").value, emitters: +$("emitters").value,
    root: +$("root").value, bpm: +$("bpm").value, region: [+$("region-start").value, +$("region-end").value],
    parameters: Object.fromEntries(values.map((value, id) => [id, value]))};
}
$("json").onclick = () => download(new Blob([JSON.stringify(settings(), null, 2)], {type: "application/json"}), "p4my-grain.json");
$("import").onchange = async () => {
  try {
    const file = $("import").files[0];
    if (!file) return;
    if (recording || capture || file.size > 65536) throw Error("Encerre a gravação e use JSON de até 64 KiB.");
    const data = JSON.parse(await file.text());
    const valid = (v, max, min = 0) => Number.isInteger(v) && v >= min && v <= max;
    if (![1, 2].includes(data.version) || (data.version === 2 && data.schema !== "p4my-grain-preset") || !data.parameters || ![8, 16, 32, 64].includes(data.pool) ||
        ![1, 4, 8].includes(data.emitters) || !valid(data.seed, 4294967295) ||
        !valid(data.root, 127) || !valid(data.bpm, 300, 20) ||
        !Array.isArray(data.region) || data.region.length !== 2 ||
        !data.region.every(v => valid(v, 1000)) || data.region[0] > data.region[1] ||
        Object.entries(data.parameters).some(([id, value]) =>
          !valid(Number(id), definitions.length - 1) || !Number.isFinite(value)))
      throw Error("Configuração granular inválida.");
    const preset = presets.findIndex(p => p.name === data.preset);
    if (preset >= 0) $("preset").value = preset;
    for (const id of ["seed", "pool", "emitters", "root", "bpm"]) $(id).value = data[id];
    [$("region-start").value, $("region-end").value] = data.region;
    const migration = data.version === 1 ? {19: 2, 22: 0, 23: 1, 24: 0} : {};
    values.forEach((_, id) => setControl(id, data.parameters[id] ?? migration[id] ?? defaults[id], false));
    pickup.clear();
    rebuild();
    draw();
  } catch (error) {reportError(error);}
  finally {$("import").value = "";}
};

function sampleMetadata(source) {
  if (!source) return Promise.resolve(null);
  const {name, rate, channels, frames, pcm} = source;
  return crypto.subtle.digest("SHA-256", pcm).then(bytes => ({
    name, rate, channels, frames,
    pcmSha256: Array.from(new Uint8Array(bytes), byte => byte.toString(16).padStart(2, "0")).join("")
  }));
}
async function evaluation(wav = null) {
  const current = settings();
  const session = {
    schema: "p4my-grain-evaluation", version: 1, build, browser: navigator.userAgent,
    rate: context?.sampleRate ?? null, quantum: latest?.quantum ?? null,
    preset: current, regionFrames: sample ? range() : null, metrics: latest ?? null, wav, errors: errors.slice(),
    capture: capture ? {initial: capture.initial, initialMetrics: capture.initialMetrics,
      events: capture.events.slice(), omitted: capture.omitted,
      clock: "performance.now relative to capture start, before worklet delivery"} : null
  };
  session.sample = await sampleMetadata(sample);
  return session;
}
const jsonBlob = value => new Blob([JSON.stringify(value, null, 2) + "\n"], {type: "application/json"});
$("capture").onclick = async () => {
  if (capture) {
    const result = evaluation();
    capture = undefined;
    lockSourceControls();
    $("capture").setAttribute("aria-pressed", "false");
    $("capture").textContent = "Capturar sessão";
    $("session").onclick = async () => {
      try {download(jsonBlob(await result), "p4my-grain-session.json");}
      catch (error) {reportError(error);}
    };
    return;
  }
  if (!node || busy || recording) {status("Ative o áudio e aguarde a fonte para capturar."); return;}
  capture = {started: performance.now(), initial: settings(), initialMetrics: latest ?? null, events: [], omitted: 0};
  lockSourceControls();
  $("capture").setAttribute("aria-pressed", "true");
  $("capture").textContent = "Encerrar captura";
  $("session").onclick = exportSession;
};
async function exportSession() {
  try {download(jsonBlob(await evaluation()), "p4my-grain-session.json");}
  catch (error) {reportError(error);}
}
$("session").onclick = exportSession;
$("bundle").onclick = async () => {
  try {
    const name = takeName, audio = take, session = await takeSession;
    download(await zipFiles({
      [name + ".wav"]: audio, [name + ".preset.json"]: jsonBlob(session.preset),
      [name + ".session.json"]: jsonBlob(session)
    }), name + ".zip");
  } catch (error) {reportError(error);}
};

let abGeneration = 0;
function stopReference() {
  ++abGeneration;
  if (reference) {reference.stop(); reference = null;}
}
function updatePair() {
  stopReference();
  const entries = pairs[+$("ab-case").value]?.[1] ?? [];
  for (const [i, item] of entries.entries())
    $("ab-" + i).textContent = item.variant;
  $("ab-2").hidden = entries.length < 3;
  $("ab-3").hidden = entries.length < 4;
}
$("ab-case").onchange = updatePair;
$("ab-stop").onclick = stopReference;
for (let i = 0; i < 4; ++i) $("ab-" + i).onclick = async () => {
  if (!node || busy || recording) {status("Ative o áudio e encerre a gravação para comparar."); return;}
  stopReference();
  const request = abGeneration;
  const entries = pairs[+$("ab-case").value]?.[1];
  const item = entries?.[i];
  if (!item) return;
  try {
    const response = await fetch("./fixtures/" + encodeURIComponent(item.output));
    if (!response.ok) throw Error("Fixture A/B indisponível");
    const audio = await context.decodeAudioData(await response.arrayBuffer());
    if (request !== abGeneration || recording) return;
    panic();
    const source = context.createBufferSource(), gain = context.createGain();
    source.buffer = audio;
    if ($("ab-level").checked) {
      const floor = 1e-8;
      const referenceRms = Math.min(...entries.map(entry => entry.benchmark.stereo_rms));
      gain.gain.value = referenceRms / Math.max(floor, item.benchmark.stereo_rms);
    }
    source.connect(gain).connect(context.destination);
    reference = source;
    source.onended = () => {
      source.disconnect();
      gain.disconnect();
      if (reference === source) reference = null;
    };
    source.start();
  } catch (error) {reportError(error);}
};

const notes = ["C","C♯","D","D♯","E","F","F♯","G","G♯","A","A♯","B"];
const computerKeys = "awsedftgyhujk";
for (let pitch = 60; pitch <= 72; ++pitch) {
  const key = document.createElement("button");
  key.className = notes[pitch % 12].includes("♯") ? "sharp" : "";
  key.dataset.note = pitch;
  key.textContent = notes[pitch % 12] + (Math.floor(pitch / 12) - 1);
  key.title = computerKeys[pitch - 60].toUpperCase();
  key.onpointerdown = event => {
    key.setPointerCapture(event.pointerId);
    note(30000 + pitch * 1024 + (event.pointerId & 1023), pitch, 104);
  };
  key.onlostpointercapture = event => off(30000 + pitch * 1024 + (event.pointerId & 1023));
  key.onkeydown = event => {
    if (!event.repeat && [" ", "Enter"].includes(event.key)) note(21000 + pitch, pitch, 104);
  };
  key.onkeyup = event => {if ([" ", "Enter"].includes(event.key)) off(21000 + pitch);};
  key.onblur = () => off(21000 + pitch);
  $("keys").append(key);
}
window.addEventListener("keydown", event => {
  if (event.repeat || event.ctrlKey || event.metaKey || event.altKey || /^(INPUT|SELECT|BUTTON)$/.test(event.target.tagName)) return;
  const key = computerKeys.indexOf(event.key.toLowerCase());
  if (key >= 0) note(22000 + key, 60 + key, 104);
});
window.addEventListener("keyup", event => {
  const key = computerKeys.indexOf(event.key.toLowerCase());
  if (key >= 0) off(22000 + key);
});
window.addEventListener("blur", () => {for (const id of held.keys()) if (id >= 20000) off(id);});

function midi(event, device) {
  const message = decodeMidi(event.data);
  if (!message) return;
  const {type, channel, a, b} = message;
  captureEvent("midi", {source: device.source, bytes: Array.from(event.data)});
  const key = `${device.source}/${channel}/${a}`;
  switch (type) {
    case "off": off(key); break;
    case "on": note(key, a, b, channel, device); break;
    case "bend":
      device.bend[channel] = message.value;
      send("bend_channel", {channel, source: device.source, value: message.value});
      break;
    case "cc": {
      if (a === 64) {
        device.pedal[channel] = b >= 64;
        releasePedalNotes();
      }
      if (a === 120) panic();
      if (a === 123) for (const [heldKey, voice] of held)
        if (voice.device === device && voice.channel === channel) off(heldKey);
      const mapping = smk25(a);
      if (!mapping) break;
      const {bank, control} = mapping;
      const def = definitions[control], options = Array.isArray(def[1]), u = b / 127;
      const target = options ? (values[control] + .5) / def[1].length :
        control === 1 ? Math.log(values[control] / 5) / Math.log(100) :
        (values[control] - def[1]) / (def[2] - def[1]);
      const pickupKey = `${key}/${control}`, prior = pickup.get(pickupKey);
      const crossed = prior && (prior.u - target) * (u - target) <= 0;
      const engaged = (prior?.engaged && prior.value === values[control]) ||
        crossed || Math.abs(u - target) <= (options ? .5 / def[1].length : .025);
      if (engaged) setControl(control, options ? Math.min(def[1].length - 1, Math.floor(u * def[1].length)) :
        control === 1 ? 5 * 100 ** u : def[1] + u * (def[2] - def[1]));
      pickup.set(pickupKey, {u, engaged, value: values[control]});
      const displayed = options ? def[1][values[control]] : Number(values[control].toFixed(3));
      $("midi-map").textContent = `${bank} · CC ${a} · ${def[0]} · ${displayed} · ${engaged ? "ativo" : "pickup"}`;
      break;
    }
  }
}
$("midi").onclick = async () => {
  try {
    if (!navigator.requestMIDIAccess) throw Error("Web MIDI indisponível neste navegador.");
    midiAccess ??= await navigator.requestMIDIAccess();
    const connect = () => {
      let count = 0;
      for (const input of midiAccess.inputs.values()) if (input.state === "connected") {
        if (!devices.has(input.id))
          devices.set(input.id, {source: ++nextSource, bend: new Int16Array(16), pedal: new Uint8Array(16)});
        const device = devices.get(input.id);
        input.onmidimessage = event => midi(event, device);
        ++count;
      }
      $("midi").textContent = "MIDI · " + count;
    };
    midiAccess.onstatechange = ({port}) => {
      if (port.type === "input" && port.state === "disconnected") {
        panic();
        const removed = devices.get(port.id);
        devices.delete(port.id);
        for (const key of pickup.keys()) if (key.startsWith(removed?.source + "/")) pickup.delete(key);
        port.onmidimessage = null;
      }
      connect();
    };
    connect();
  } catch (error) {reportError(error);}
};
loadPreset(0);
useDemo();
listFixtures();
$("start").disabled = false;
