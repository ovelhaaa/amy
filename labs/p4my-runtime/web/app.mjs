import {Engine, loadAssets, maxBufferMs} from "./engine.mjs";
import {midi, Performance, qwerty, localChannel} from "./performance.mjs";

const $ = id => document.getElementById(id);
const make = (tag, value = "") => Object.assign(document.createElement(tag), {textContent: value});
const familyName = family => family === 0 ? "FM" : "Juno";
const patchLabel = patch => patch ? `#${patch.id} ${patch.name}` : "—";
const fmt = value => value == null ? "—" : Number(value.toFixed(3)).toLocaleString("pt-BR");
const descriptors = [
    [0, "Cutoff Juno (Hz)", 20, 18000, 1],
    [5, "Nível FM · operador 2 (índice 1)", 0, 100, 0.01],
    [11, "Ratio FM · operador 2 (índice 1)", 0.5, 16, 0.01],
    ["time", "Delay Time (ms)", 10, 1000, 1],
    ["feedback", "Delay Feedback", 0, 0.95, 0.01],
    ["mix", "Delay Mix", 0, 1, 0.01]
];
let manifest, state, metrics, timing, queue, rate, desiredPatch, midiAccess, input, inputId;
let engineErrors = 0, patchError = "";
const monitor = [], keys = [], edits = new Map(), pending = new Map();
const echoDesired = [350, 0.4, 0];
const engine = new Engine(report);
const playing = new Performance((...args) => engine.command(...args));

function definitions(id, pairs) {
    $(id).replaceChildren(...pairs.flatMap(([title, value]) => [make("dt", title), make("dd", value ?? "—")]));
}

function catalog() {
    const query = $("search").value.trim().toLocaleLowerCase();
    const family = $("family").value;
    const list = manifest.patches.filter(patch =>
        (!family || String(patch.family) === family) && patch.name.toLocaleLowerCase().includes(query));
    const groups = new Map();
    for (const patch of list) {
        if (!groups.has(patch.family)) {
            groups.set(patch.family, Object.assign(make("optgroup"), {label: familyName(patch.family)}));
        }
        groups.get(patch.family).append(new Option(patchLabel(patch), patch.id));
    }
    $("patch").replaceChildren(...groups.values());
    $("patch").value = desiredPatch;
    $("patch").disabled = !list.length;
    $("prev").disabled = $("next").disabled = !list.length;
    return list;
}

function selectPatch(id) {
    if (!manifest?.patches.some(patch => patch.id === id)) return;
    desiredPatch = id;
    catalog();
    patchError = "";
    engine.patch(id);
    drawState();
}

function buildEdits() {
    descriptors.forEach(([id, title, min, max, step], index) => {
        const row = Object.assign(make("div"), {className: "edit"});
        const input = Object.assign(make("input"), {type: "range", min, max, step, disabled: true});
        const label = make("label", title);
        label.append(input);
        const readout = make("output");
        row.append(label, readout);
        const edit = {id, input, readout, value: null, requested: null, seq: null};
        if (index < 3) {
            const button = edit.button = make("button", "Original");
            button.setAttribute("aria-label", `Restaurar ${title}`);
            button.disabled = true;
            button.onclick = () => track(engine.command("clear", id), [edit], "original");
            row.append(button);
        }
        input.oninput = () => {
            const value = Number(input.value);
            if (index < 3) track(engine.command("edit", id, value), [edit], value);
            else {
                echoDesired[index - 3] = value;
                track(engine.command("echo", ...echoDesired), [...edits.values()].slice(3), echoDesired.slice());
            }
        };
        $("edits").append(row);
        edits.set(id, edit);
    });
}

function track(seq, group, value) {
    if (!seq) return;
    pending.set(seq, group);
    group.forEach((edit, i) => {
        edit.seq = seq;
        edit.requested = Array.isArray(value) ? value[i] : value;
    });
    $("edit-state").textContent = "Aguardando confirmação";
    drawEdits();
}

function drawEdits() {
    const patch = manifest?.patches.find(p => p.id === state?.patch);
    [...edits.values()].forEach((edit, index) => {
        const isParameter = index < 3;
        const enabled = Boolean(state && (isParameter ? patch?.parameters.includes(edit.id) : state.echo));
        edit.value = (isParameter ? state?.effective?.[index] : state?.echo?.[index - 3]) ?? null;
        edit.input.disabled = !enabled || !engine.accepting;
        if (edit.button) edit.button.disabled = edit.input.disabled;
        if (edit.requested == null && edit.value != null && edit.input !== document.activeElement)
            edit.input.value = edit.value;
        const requested = typeof edit.requested === "string" ? edit.requested : fmt(edit.requested);
        edit.readout.textContent = `Solicitado ${requested} · aplicado ${fmt(edit.value)}`;
    });
}

function drawState() {
    const applied = manifest?.patches.find(patch => patch.id === state?.patch);
    const desired = manifest?.patches.find(patch => patch.id === desiredPatch);
    $("patch-state").textContent = `Solicitado ${patchLabel(desired)} · aplicado ${patchLabel(applied)}${patchError ? " · " + patchError : ""}`;
    $("active").textContent = state ? `${state.active} ${state.active === 1 ? "nota ativa" : "notas ativas"}` : "—";
    drawEdits();
    if (manifest) definitions("engine-info", [
        ["AudioContext", rate ? `${rate} Hz` : null], ["Runtime", `${manifest.profile.sampleRateHz} Hz`],
        ["Perfil", manifest.musicalProfile], ["Polifonia", String(manifest.profile.voices)],
        ["Backend", "P4my WASM / AudioWorklet"], ["Build", manifest.revision.slice(0, 12)],
        ["ROM", manifest.romSha256.slice(0, 12)], ["WASM", manifest.wasmSha256.slice(0, 12)]
    ]);
}

function diagnostics() {
    const ms = value => value == null ? null : `${value.toFixed(3)} ms`;
    const count = value => value?.toLocaleString("pt-BR");
    const render = timing?.timing;
    definitions("diagnostics", [
        ["Sustain", state && (state.sustain ? "Ligado" : "Desligado")],
        ["Família aplicada", state && familyName(state.family)], ["Revisão de edição", count(state?.editRevision)],
        ["Revisão de FX", count(state?.fxRevision)], ["Geração do runtime", count(state?.generation)],
        ["Geração do transporte", engine.session ? count(engine.epoch) : null],
        ["Render médio", ms(render?.mean)], ["Render P95 / P99", render ? `${ms(render.p95)} / ${ms(render.p99)}` : null],
        ["Render máximo", ms(render?.max)], ["Materialização máxima", ms(render?.loadMax)],
        ["Tempo DSP / bloco", render ? `${(100 * render.mean / (256 / 48)).toFixed(1)}%` : null],
        ["Quantum observado", count(metrics?.quantum)], ["Frames consumidos", count(metrics?.frames)],
        ["Underruns / frames ausentes", metrics ? `${metrics.underruns} / ${metrics.missingFrames}` : null],
        ["Overruns", count(metrics?.overruns)], ["Comandos na fila / descartados", queue ? `${queue.pending} / ${queue.dropped}` : null],
        ["Comandos recusados pelo Worker", count(timing?.rejected)], ["Clipping (amostras)", count(state?.clipped)],
        ["Erros do engine", count(engineErrors)], ["OOM", count(state?.oom)], ["Memória WASM", timing ? `${timing.memory / 1048576} MiB` : null],
        ["Buffer estimado / limite", metrics ? `${ms(metrics.buffered / 48)} / ${ms(maxBufferMs)}` : null],
        ["Pico PCM L / R", metrics ? `${fmt(metrics.peakL)} / ${fmt(metrics.peakR)}` : null]
    ]);
}

function report(type, value) {
    switch (type) {
        case "phase":
            $("phase").textContent = value;
            $("start").disabled = Boolean(engine.session || engine.closing || !manifest);
            $("stop").disabled = !engine.session;
            $("panic").disabled = !engine.session;
            $("sustain").disabled = $("bend").disabled = !engine.accepting;
            keys.forEach(key => { key.disabled = !engine.accepting; });
            drawEdits();
            break;
        case "closed": $("start").disabled = !manifest; break;
        case "reset":
            playing.reset();
            $("sustain").checked = false;
            $("bend").value = 0;
            for (const key of keys) key.classList.remove("pressed");
            for (const edit of edits.values()) { edit.seq = null; edit.requested = null; }
            pending.clear();
            $("edit-state").textContent = "";
            if (!value) { state = metrics = timing = queue = rate = null; drawState(); }
            break;
        case "result": {
            const group = pending.get(value.seq);
            if (group) {
                pending.delete(value.seq);
                if (group.some(edit => edit.seq === value.seq)) $("edit-state").textContent = value.status || "Aceito pelo runtime";
                for (const edit of group) if (edit.seq === value.seq) edit.seq = null;
                drawEdits();
            } else if (value.status && engine.session?.barrier?.seq === value.seq) {
                patchError = String(value.status);
                drawState();
            }
            break;
        }
        case "state":
            if (value.echo && state?.fxRevision !== value.fxRevision && ![...pending.values()].some(group => group.length === 3))
                echoDesired.splice(0, 3, ...value.echo);
            state = value;
            drawState();
            break;
        case "metrics": metrics = value; break;
        case "queue": queue = value; break;
        case "timing": timing = value; break;
        case "rate": rate = value; drawState(); break;
        case "error": engineErrors++; $("error").hidden = false; $("error").textContent = value; break;
    }
    if (!["queue", "result"].includes(type)) diagnostics();
}

function setupKeys() {
    const blacks = [1, 3, 6, 8, 10, 13, 15];
    let white = 0;
    // The final accidental extends half a black key past the ninth white key.
    const whiteSpan = 9 + 0.29;
    for (let index = 0; index < qwerty.length; index++) {
        const black = blacks.includes(index);
        const key = make("button", qwerty[index].toUpperCase());
        key.className = black ? "key black" : "key";
        key.style.left = `${(white - (black ? 0.29 : 0)) * 100 / whiteSpan}%`;
        key.style.width = `${(black ? 0.58 : 1) * 100 / whiteSpan}%`;
        key.disabled = true;
        key.onpointerdown = event => {
            event.preventDefault();
            key.setPointerCapture(event.pointerId);
            playKey(`pointer:${event.pointerId}`, index);
        };
        const release = event => releaseKey(`pointer:${event.pointerId}`, index);
        key.onpointerup = key.onpointercancel = key.onlostpointercapture = release;
        key.onkeydown = event => {
            if (event.key === " " || event.key === "Enter") {
                event.preventDefault();
                if (!event.repeat) playKey("keyboard-button:" + index, index);
            }
        };
        key.onkeyup = event => {
            if (event.key === " " || event.key === "Enter") releaseKey("keyboard-button:" + index, index);
        };
        if (!black) white++;
        $("keyboard").append(key);
        keys.push(key);
    }
}

function playKey(owner, index) {
    if (!engine.accepting) return;
    const note = 12 * (1 + Number($("octave").value)) + index;
    const velocity = Math.min(127, Math.max(1, Math.round($("velocity").value) || 100));
    if (playing.on(owner, localChannel, note, velocity)) keys[index].classList.add("pressed");
}

function releaseKey(owner, index) {
    playing.off(owner);
    keys[index]?.classList.remove("pressed");
}

function handleMidi(event) {
    const message = midi(event.data);
    const selected = $("midi-channel").value;
    const bytes = Array.from(event.data, value => value.toString(16).padStart(2, "0")).join(" ");
    monitor.unshift(`${Math.round(event.timeStamp)} ms  ${bytes}${message ? `  ch ${message.channel + 1} ${message.type}` : ""}`);
    monitor.length = Math.min(6, monitor.length);
    $("midi-monitor").textContent = monitor.join("\n");
    if (!message || !engine.accepting || (selected && Number(selected) !== message.channel + 1)) return;
    const {type, id, channel, value} = message;
    const owner = `midi:${channel}:${id}`;
    if (type === "on") playing.on(owner, channel, id, value);
    else if (type === "off") playing.off(owner);
    else if (type === "sustain") playing.pedal(`midi-pedal:${channel}`, channel, value);
    else if (type === "channelOff") playing.channelOff(channel, value);
    else engine.command(type, channel, 0, value);
}

function midiPorts() {
    const ports = [...midiAccess.inputs.values()].filter(port => port.state === "connected");
    if (!inputId) inputId = ports[0]?.id;
    const now = ports.find(port => port.id === inputId);
    if (input !== now) {
        if (input) { input.onmidimessage = null; engine.panic(); }
        input = now;
        if (input) input.onmidimessage = handleMidi;
    }
    $("midi-device").replaceChildren(...ports.map(port => new Option(port.name || port.id, port.id)));
    $("midi-device").value = inputId || "";
    $("midi-device").disabled = !ports.length;
    $("midi-status").textContent = input ? "Conectado" : "Aguardando dispositivo";
}

$("start").onclick = () => { $("error").hidden = true; engine.start(manifest, desiredPatch); };
$("stop").onclick = () => engine.stop();
$("panic").onclick = () => engine.panic();
$("patch").onchange = () => selectPatch(Number($("patch").value));
$("search").oninput = $("family").onchange = () => catalog();
for (const [id, step] of [["prev", -1], ["next", 1]]) $(id).onclick = () => {
    const list = catalog();
    const index = list.findIndex(patch => patch.id === desiredPatch);
    const next = index < 0 ? (step > 0 ? 0 : list.length - 1) : (index + step + list.length) % list.length;
    if (list[next]) selectPatch(list[next].id);
};
$("sustain").onchange = () => playing.pedal("ui", localChannel, $("sustain").checked);
$("bend").oninput = () => engine.command("bend", localChannel, 0, Number($("bend").value));
$("bend").onchange = () => { $("bend").value = 0; $("bend").oninput(); };
$("midi-enable").onclick = async () => {
    $("midi-enable").disabled = true;
    try {
        if (!navigator.requestMIDIAccess) throw Error("Web MIDI indisponível neste navegador");
        midiAccess = await navigator.requestMIDIAccess({sysex: false});
        midiAccess.onstatechange = midiPorts;
        midiPorts();
    } catch (error) {
        $("midi-status").textContent = error.message;
        $("midi-enable").disabled = false;
    }
};
$("midi-device").onchange = () => { inputId = $("midi-device").value; midiPorts(); };
$("midi-channel").onchange = () => engine.panic();
for (let i = 0; i < 16; i++) $("midi-channel").add(new Option(String(i + 1), String(i + 1)));
for (let i = 1; i <= 7; i++) $("octave").add(new Option(String(i), i, i === 4, i === 4));
const keyIndex = event => /^Key[A-Z]$/.test(event.code) ? qwerty.indexOf(event.code.at(-1).toLowerCase()) : -1;
window.addEventListener("keydown", event => {
    if (event.key === "Escape" && !event.repeat) { engine.panic(); return; }
    if (event.repeat || event.ctrlKey || event.altKey || event.metaKey ||
        event.target.closest?.("input, select, textarea, [contenteditable]")) return;
    const index = keyIndex(event);
    if (index >= 0) { event.preventDefault(); playKey(event.code, index); }
});
window.addEventListener("keyup", event => releaseKey(event.code, keyIndex(event)));
window.addEventListener("blur", () => engine.panic());
document.addEventListener("visibilitychange", () => { if (document.hidden) engine.panic(); });
window.addEventListener("pagehide", () => engine.stop());

buildEdits();
setupKeys();
$("sustain").disabled = $("bend").disabled = true;
loadAssets().then(build => {
    manifest = build;
    desiredPatch = manifest.patches[0].id;
    $("catalog-size").textContent = `${manifest.patches.length} patches admitidos de ${manifest.profile.romFactoryCount} entradas FM/Juno na ROM`;
    catalog();
    drawState();
    diagnostics();
    $("start").disabled = false;
}).catch(error => report("error", error.message));
