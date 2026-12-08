import {demoSample, encodeWav, readWav} from "./wave.js";

const $ = id => document.getElementById(id);
const status = message => $("status").textContent = message;
const presetResponse = await fetch("./presets.json");
const presets = await presetResponse.json();
const definitions = [
  ["Position",0,1,.001,.35,"%"], ["Size",5,500,1,105,"ms"], ["Density",.5,80,.1,21,"/s"],
  ["Spray",0,1,.01,.08,"%"], ["Pitch",-24,24,.1,0,"st"], ["Pitch Spread",0,12,.01,.13,"st"],
  ["Scan",-2,2,.01,.06,"×"], ["Stereo Spread",0,1,.01,.8,"%"], ["Jitter",0,1,.01,.15,"%"],
  ["Reverse Probability",0,1,.01,0,"%"], ["Size Spread",0,1,.01,.1,"%"], ["Texture",["Hann","Triangular","Trapezoidal"],0],
  ["Attack",1,2000,1,35,"ms"], ["Release",1,3000,1,300,"ms"], ["Gain",0,1,.01,.65,"%"],
  ["Interpolação",["Linear","Hermite"],0], ["Scheduler",["Regular","Random","Jitter"],2],
  ["Bordas",["Wrap","Clamp","Reflect","Fade"],0], ["Dispersão de pitch",["Contínua","Semitons","Oitavas","Quinta/Oitava"],0],
  ["Compensação",["Fixa","Estimada","Medida"],2], ["Freeze",["Off","On"],0],
  ["Distribuição",["Uniforme","Triangular","Central"],0]
];
const values = definitions.map(def => Array.isArray(def[1]) ? def[2] : def[4]);
const defaults = values.slice(), controls = [];
const held = new Map(), bend = new Int16Array(16);
const canvas = $("wave"), painter = canvas.getContext("2d");
const fetchModule = () => WebAssembly.compileStreaming(fetch("./grain.wasm"));
let context, node, modulePromise, changing = false, busy = false, hold = false, take, recording = false;
let sample, waveform, stats, serial = 0, upload, pendingStats = false, midiAccess;

function send(type, fields = {}, transfer = []) {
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
  $(id < 8 ? "primary-controls" : "extra-controls").append(label);
  controls[id] = {input, dial, output};
  showControl(id);
});

function setControl(id, number, publish = true) {
  if (!Number.isInteger(id) || !Number.isFinite(number) || !definitions[id]) return;
  const def = definitions[id];
  values[id] = Array.isArray(def[1]) ? Math.min(def[1].length - 1, Math.max(0, Math.trunc(number))) :
    Math.max(def[1], Math.min(def[2], number));
  showControl(id);
  if (publish) parameters([id]);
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
  stats = undefined;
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
  if (!stats) return;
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
    send("chunk", {id, pcm}, [pcm.buffer]);
  } else send("commit", {id});
}

function transfer(next) {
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
    status(msg.ok ? "Áudio ativo · " + context.sampleRate / 1000 + " kHz" : "Falha ao carregar fonte");
  } else if (msg.type === "stats") {
    pendingStats = false;
    if (busy) return;
    stats = msg.stats;
    $("level").value = msg.peak;
    $("grains").textContent = stats[7] + " / " + stats[14] + " grãos";
    $("voices").textContent = stats[9] + " emitters";
    $("drops").textContent = stats[3] + " descartes";
    $("fires").textContent = msg.rate.toFixed(1) + " grãos/s";
    if (msg.full && recording) finishTake();
    draw();
  } else if (msg.type === "take") {
    take = encodeWav(msg.pcm, msg.count, context.sampleRate);
    $("wav").disabled = msg.count === 0;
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
    node.onprocessorerror = () => {status("Falha no processador de áudio");};
    node.connect(context.destination);
    pendingStats = false;
    parameters();
    send("seed", {value: +$("seed").value});
    transfer(sample);
    $("start").textContent = "Reiniciar áudio";
  } catch (error) {
    modulePromise = null;
    status(error.message);
  } finally {changing = false;}
}

function note(id, pitch, velocity, channel = 0) {
  if (!node || busy || changing) return;
  held.set(id, {pitch, channel});
  send("note", {id, pitch, velocity, channel});
  if (bend[channel]) send("bend", {id, value: bend[channel]});
  $("keys").querySelector('[data-note="' + pitch + '"]')?.classList.add("pressed");
}
function off(id) {
  const stored = held.get(id);
  if (!stored) return;
  send("off", {id});
  held.delete(id);
  if (![...held.values()].some(v => v.pitch === stored.pitch))
    $("keys").querySelector('[data-note="' + stored.pitch + '"]')?.classList.remove("pressed");
}
function sustain(down) {
  hold = down;
  $("hold").setAttribute("aria-pressed", hold);
  for (let channel = 0; channel < 16; ++channel) send("sustain", {channel, down});
}
function panic() {
  send("panic");
  held.clear();
  bend.fill(0);
  sustain(false);
  $("keys").querySelectorAll(".pressed").forEach(key => key.classList.remove("pressed"));
}
function finishTake() {
  send("finish");
  recording = false;
  $("record").textContent = "Gravar saída";
}
function rebuild() {
  if (recording) {status("Encerre a gravação antes de reiniciar."); return;}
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
  } catch (error) {status(error.message);}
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
  } catch { /* A build without the optional fixtures uses only the embedded demos. */ }
}
function loadPreset(index) {
  const preset = presets[index];
  if (!preset) return;
  values.forEach((_, id) => setControl(id, preset.parameters[id] ?? defaults[id], false));
  parameters();
  $("preset").title = "Pool recomendado: " + preset.pool;
}
presets.forEach((preset, i) => $("preset").add(new Option(preset.name, i)));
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
  } catch (error) {status(error.message);}
  finally {$("file").value = "";}
});
$("play").onclick = () => note(12000, +$("root").value, 110);
$("stop").onclick = () => {for (const id of held.keys()) off(id); sustain(false);};
$("panic").onclick = panic;
$("hold").onclick = () => sustain(!hold);
$("freeze").onclick = () => setControl(20, 1 - values[20]);
$("record").onclick = () => {
  if (!node) {status("Ative o áudio para gravar."); return;}
  if (recording) {finishTake(); return;}
  const buffer = new Float32Array(context.sampleRate * 2 * 60);
  send("record", {buffer}, [buffer.buffer]);
  recording = true;
  $("record").textContent = "Encerrar gravação";
};
$("wav").onclick = () => {if (take) download(take, "p4my-grain.wav");};

function settings() {
  return {version: 1, source: sample.name, preset: $("preset").selectedOptions[0].textContent,
    seed: +$("seed").value, pool: +$("pool").value, emitters: +$("emitters").value,
    root: +$("root").value, bpm: +$("bpm").value, region: [+$("region-start").value, +$("region-end").value],
    parameters: Object.fromEntries(values.map((value, id) => [id, value]))};
}
$("json").onclick = () => download(new Blob([JSON.stringify(settings(), null, 2)], {type: "application/json"}), "p4my-grain.json");
$("import").onchange = async () => {
  try {
    const file = $("import").files[0];
    if (!file) return;
    if (recording || file.size > 65536) throw Error("Encerre a gravação e use JSON de até 64 KiB.");
    const data = JSON.parse(await file.text());
    const valid = (v, max, min = 0) => Number.isInteger(v) && v >= min && v <= max;
    if (data.version !== 1 || !data.parameters || ![8, 16, 32, 64].includes(data.pool) ||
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
    values.forEach((_, id) => setControl(id, data.parameters[id] ?? defaults[id], false));
    rebuild();
    draw();
  } catch (error) {status(error.message);}
  finally {$("import").value = "";}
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

const mapped = [0, 1, 2, 3, 5, 6, 7, 11];
function midi({data}) {
  if (data.length !== 3) return;
  const [statusByte, a, b] = data, channel = statusByte & 15, id = channel * 128 + a;
  switch (statusByte & 240) {
    case 0x80: off(id); break;
    case 0x90: if (b) note(id, a, b, channel); else off(id); break;
    case 0xe0:
      bend[channel] = (a | (b << 7)) - 8192;
      for (const [key, stored] of held) if (key < 2048 && stored.channel === channel)
        send("bend", {id: key, value: bend[channel]});
      break;
    case 0xb0:
      if (a === 64) send("sustain", {channel, down: hold || b >= 64});
      if (a === 120 || a === 123) panic();
      if (a >= 21 && a <= 36) {
        const control = mapped[(a - 21) % 8];
        const [, min, max] = definitions[control], u = b / 127;
        setControl(control, control === 11 ? Math.min(2, Math.floor(u * 3)) :
          control === 1 ? 5 * 100 ** u : min + u * (max - min));
      }
      break;
  }
}
$("midi").onclick = async () => {
  try {
    if (!navigator.requestMIDIAccess) throw Error("Web MIDI indisponível neste navegador.");
    midiAccess ??= await navigator.requestMIDIAccess();
    const connect = () => {
      let count = 0;
      for (const input of midiAccess.inputs.values()) if (input.state === "connected") {
        input.onmidimessage = midi; ++count;
      }
      $("midi").textContent = "MIDI · " + count;
    };
    midiAccess.onstatechange = event => {if (event.port.state === "disconnected") panic(); connect();};
    connect();
  } catch (error) {status(error.message);}
};
loadPreset(0);
useDemo();
listFixtures();
