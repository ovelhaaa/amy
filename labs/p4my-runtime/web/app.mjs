import {Engine, loadAssets} from "./engine.mjs";
import {PROFILES, DEFAULT_PROFILE, framesToMs} from "./pcm.mjs";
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
let engineErrors = 0, patchError = "", dispatchTimestamp;
let latestExport, transition;
const profileKey = "p4my.pcm-profile";
const profileName = id => id[0].toUpperCase() + id.slice(1);
const profileSelect = $("latency-profile");
for (const profile of Object.values(PROFILES)) {
    const label = profileName(profile.id);
    profileSelect.add(new Option(`${label} · ${profile.blocks} blocos${profile.id === DEFAULT_PROFILE ? "" : " (experimental)"}`, profile.id));
}
profileSelect.value = DEFAULT_PROFILE;
try {
    const saved = localStorage.getItem(profileKey);
    if (Object.hasOwn(PROFILES, saved)) profileSelect.value = saved;
} catch { /* Storage can be unavailable in private/embedded contexts. */ }
function storeProfile() {
    try { localStorage.setItem(profileKey, profileSelect.value); } catch { /* Keep the session choice. */ }
}
const monitor = [], keys = [], edits = new Map(), pending = new Map();
const echoDesired = [350, 0.4, 0];
const engine = new Engine(report);
const keyOwners = new Map();
const playing = new Performance(
    (...args) => engine.commandAt(dispatchTimestamp ?? performance.now(), ...args),
    owner => {
        if (keyOwners.has(owner)) clearKey(owner);
        if (owner === "ui") $("sustain").checked = false;
    });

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

const ms = value => Number.isFinite(value) ? `${fmt(value)} ms` : null;
const count = value => Number.isFinite(value) ? value.toLocaleString("pt-BR") : null;

function diagnostics() {
    definitions("diagnostics", [
        ["Sustain", state && (state.sustain ? "Ligado" : "Desligado")],
        ["Família aplicada", state && familyName(state.family)], ["Revisão de edição", count(state?.editRevision)],
        ["Revisão de FX", count(state?.fxRevision)], ["Geração do runtime", count(state?.generation)],
        ["Geração do transporte", engine.session ? count(engine.epoch) : null],
        ["Comandos recusados pelo Worker", count(timing?.rejected)], ["Clipping (amostras)", count(state?.clipped)],
        ["Erros do engine", count(engineErrors)], ["OOM", count(state?.oom)],
        ["Memória WASM", timing ? `${timing.memory / 1048576} MiB` : null],
        ["Pico PCM L / R", metrics ? `${fmt(metrics.peakL)} / ${fmt(metrics.peakR)}` : null]
    ]);
}

function audioPerformance() {
    const session = engine.session;
    const config = session?.profile;
    const context = session?.context;
    const render = timing?.timing;
    const fifo = $("fifo");
    fifo.max = config?.frames ?? 1;
    fifo.value = metrics?.buffered ?? 0;
    const jitter = metrics?.jitterSamples ? framesToMs(metrics.jitterTotal / metrics.jitterSamples) : null;
    const base = context?.baseLatency;
    const output = context?.outputLatency;
    const warning = $("audio-recovery");
    warning.hidden = (metrics?.underruns ?? 0) < 2;
    warning.textContent = !config || config.id === DEFAULT_PROFILE ? "Interrupções recorrentes com o perfil Safe." :
        "Interrupções recorrentes. Pare o áudio e selecione um perfil com mais blocos.";
    definitions("audio-metrics", [
        ["Perfil ativo", config && profileName(config.id)], ["Worker", engine.phase],
        ["Taxa interna / contexto", rate ? `${manifest.profile.sampleRateHz} / ${rate} Hz` : null],
        ["Quantum", count(metrics?.quantum)],
        ["FIFO atual / capacidade", config ? `${count(metrics?.buffered) ?? "—"} / ${config.frames} frames` : null],
        ["FIFO mín. / média / máx.", metrics?.occupancySamples ?
            `${count(metrics.minBuffered)} / ${Math.round(metrics.occupancyTotal / metrics.occupancySamples)} / ${count(metrics.maxBuffered)} frames` : null],
        ["Buffer atual estimado", metrics ? ms(framesToMs(metrics.buffered)) : null],
        ["Jitter médio / máx.", jitter == null ? null : `${ms(jitter)} / ${ms(framesToMs(metrics.jitterMax))}`],
        ["Base / saída do navegador", context ? `${ms(base * 1000) ?? "—"} / ${ms(output * 1000) ?? "—"}` : null],
        ["Render médio / máx.", render ? `${ms(render.mean)} / ${ms(render.max)}` : null],
        ["Render P95 / P99", render ? `${ms(render.p95)} / ${ms(render.p99)}` : null],
        ["Frames renderizados / consumidos", metrics ? `${count(timing?.renderedFrames) ?? "—"} / ${count(metrics.frames)}` : null],
        ["Underruns / frames ausentes", metrics ? `${metrics.underruns} / ${metrics.missingFrames}` : null],
        ["Overruns", count(metrics?.overruns)],
        ["Descartes / Panics de segurança", queue ? `${queue.dropped} / ${queue.recoveries}` : null]
    ]);
    if (config && metrics && manifest) {
        latestExport = {schema: 1, capturedAt: new Date().toISOString(), build: manifest,
            browser: navigator.userAgent, config, sampleRate: rate, baseLatency: base, outputLatency: output,
            phase: engine.phase, queue, state, metrics, timing, transition};
    }
    $("export-performance").disabled = !latestExport;
}

function report(type, value) {
    switch (type) {
        case "phase":
            $("phase").textContent = value;
            $("start").disabled = Boolean(engine.session || engine.closing || !manifest);
            $("stop").disabled = !engine.session;
            profileSelect.disabled = $("safe-profile").disabled = Boolean(engine.session || engine.closing);
            $("panic").disabled = !engine.session;
            $("sustain").disabled = $("bend").disabled = !engine.accepting;
            keys.forEach(key => { key.disabled = !engine.accepting; });
            drawEdits();
            break;
        case "closed":
            $("start").disabled = !manifest;
            profileSelect.disabled = $("safe-profile").disabled = false;
            break;
        case "reset":
            playing.reset();
            keyOwners.clear();
            $("sustain").checked = false;
            $("bend").value = 0;
            for (const key of keys) key.classList.remove("pressed");
            for (const edit of edits.values()) { edit.seq = null; edit.requested = null; }
            pending.clear();
            $("edit-state").textContent = "";
            if (!value) { state = metrics = timing = queue = rate = null; drawState(); }
            break;
        case "result": {
            playing.result(value);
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
        case "transition": transition = value; break;
        case "queue": queue = value; break;
        case "timing": timing = value; break;
        case "rate": rate = value; drawState(); break;
        case "error": engineErrors++; $("error").hidden = false; $("error").textContent = value; break;
    }
    if (["metrics", "phase", "closed", "rate", "error"].includes(type)) {
        diagnostics();
        audioPerformance();
    }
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
            playKey(`pointer:${event.pointerId}`, index, event.timeStamp);
        };
        const release = event => releaseKey(`pointer:${event.pointerId}`, event.timeStamp);
        key.onpointerup = key.onpointercancel = key.onlostpointercapture = release;
        key.onkeydown = event => {
            if (event.key === " " || event.key === "Enter") {
                event.preventDefault();
                if (!event.repeat) playKey("keyboard-button:" + index, index, event.timeStamp);
            }
        };
        key.onkeyup = event => {
            if (event.key === " " || event.key === "Enter") releaseKey("keyboard-button:" + index, event.timeStamp);
        };
        if (!black) white++;
        $("keyboard").append(key);
        keys.push(key);
    }
}

function atInputTime(timestamp, action) {
    const previous = dispatchTimestamp;
    dispatchTimestamp = timestamp;
    try { return action(); }
    finally { dispatchTimestamp = previous; }
}

function playKey(owner, index, timestamp) {
    if (!engine.accepting) return;
    const note = 12 * (1 + Number($("octave").value)) + index;
    const velocity = Math.min(127, Math.max(1, Math.round($("velocity").value) || 100));
    if (atInputTime(timestamp, () => playing.on(owner, localChannel, note, velocity))) {
        keyOwners.set(owner, index);
        keys[index].classList.add("pressed");
    }
}

function clearKey(owner) {
    const index = keyOwners.get(owner);
    keyOwners.delete(owner);
    if (![...keyOwners.values()].includes(index)) keys[index]?.classList.remove("pressed");
}

function releaseKey(owner, timestamp) {
    atInputTime(timestamp, () => playing.off(owner));
    clearKey(owner);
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
    atInputTime(event.timeStamp, () => {
        if (type === "on") playing.on(owner, channel, id, value);
        else if (type === "off") playing.off(owner);
        else if (type === "sustain") playing.pedal(`midi-pedal:${channel}`, channel, value);
        else if (type === "channelOff") playing.channelOff(channel, value, source => source.startsWith("midi:") || source.startsWith("midi-pedal:"));
        else engine.commandAt(dispatchTimestamp, type, channel, 0, value);
    });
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

profileSelect.onchange = storeProfile;
$("safe-profile").onclick = () => { profileSelect.value = DEFAULT_PROFILE; storeProfile(); };
$("export-performance").onclick = () => {
    const url = URL.createObjectURL(new Blob([JSON.stringify(latestExport, null, 2)], {type: "application/json"}));
    const link = Object.assign(make("a"), {href: url, download: `p4my-${latestExport.config.id}.json`});
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
};
$("start").onclick = () => {
    $("error").hidden = true;
    latestExport = transition = null;
    engine.start(manifest, desiredPatch, profileSelect.value);
};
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
$("sustain").onchange = () => { if (!playing.pedal("ui", localChannel, $("sustain").checked)) $("sustain").checked = false; };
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
    if (index >= 0) { event.preventDefault(); playKey(event.code, index, event.timeStamp); }
});
window.addEventListener("keyup", event => releaseKey(event.code, event.timeStamp));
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
    audioPerformance();
    $("start").disabled = false;
}).catch(error => report("error", error.message));
