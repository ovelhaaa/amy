import {ABI, Runtime} from "./runtime.mjs";
import {BLOCK, RATE, sameProfile} from "./pcm.mjs";
import {absoluteNow, Samples} from "./timing.mjs";
import {BATCH, valid} from "./protocol.mjs";

let runtime, pcmPort, profile, lastParameterRevision, trace;
const dispatch = new Samples(), queue = new Samples(), workerDelivery = new Samples();
const dispatchToSend = new Samples(), applyLatency = new Samples(), appliedToRender = new Samples();
let waitingToRender = [];
let epoch = 0, sequence = 0, lastCommand = 0, blocks = 0, rejected = 0, stopped = false;
let sumMs = 0, maxMs = 0, loadMaxMs = 0;
const histogram = new Uint32Array(201); // 0.05 ms buckets, final bucket >= 10 ms.
const send = (type, fields = {}) => postMessage({type, ...fields});

function readState() {
    const state = runtime.state();
    const revision = [state.patchRevision, state.editRevision, state.fxRevision, state.echo?.[0]].join();
    if (revision !== lastParameterRevision && state.patchState === 0) {
        state.parameters = runtime.parameterState();
        lastParameterRevision = revision;
    }
    return state;
}

function percentile(fraction) {
    const target = Math.ceil(blocks * fraction);
    let accumulated = 0;
    for (let i = 0; i < histogram.length; i++) {
        accumulated += histogram[i];
        if (accumulated >= target) return i === histogram.length - 1 ? maxMs : (i + 1) * 0.05;
    }
    return 0;
}

function render(packet) {
    if (stopped) return;
    const start = performance.now();
    packet.pcm.set(runtime.render());
    const elapsed = performance.now() - start;
    blocks++;
    sumMs += elapsed;
    maxMs = Math.max(maxMs, elapsed);
    histogram[Math.min(histogram.length - 1, Math.floor(elapsed * 20))]++;
    packet.epoch = epoch;
    packet.sequence = sequence++;
    packet.sentAt = absoluteNow();
    for (const applied of waitingToRender) appliedToRender.add(packet.sentAt - applied);
    waitingToRender.length = 0;
    pcmPort.postMessage(packet, [packet.pcm.buffer]);
    if (blocks % 32 === 0) {
        send("state", {epoch, state: readState(), timing: {blocks, mean: sumMs / blocks,
            p95: percentile(0.95), p99: percentile(0.99), max: maxMs, loadMax: loadMaxMs},
            flow: {dispatch: dispatch.snapshot(), dispatchToSend: dispatchToSend.snapshot(), queue: queue.snapshot(), workerDelivery: workerDelivery.snapshot(),
                apply: applyLatency.snapshot(), appliedToRender: appliedToRender.snapshot()},
            renderedFrames: blocks * BLOCK, rejected, memory: runtime.w.memory.buffer.byteLength});
    }
}

function fail(error) {
    if (stopped) return;
    stopped = true;
    send("error", {message: String(error), state: runtime?.state()});
    pcmPort?.close();
}

function apply(cmd, received, sentAt) {
    if (!valid(cmd) || cmd.epoch !== epoch || cmd.seq <= lastCommand) {
        rejected++;
        return {seq: cmd?.seq, epoch: cmd?.epoch, status: "Geração ou comando inválido"};
    }
    lastCommand = cmd.seq;
    const start = performance.now();
    const status = runtime.command(cmd);
    if (Number.isFinite(cmd.enqueuedAt)) {
        dispatch.add(cmd.enqueuedAt - cmd.eventAt);
        dispatchToSend.add(sentAt - cmd.eventAt);
        queue.add(sentAt - cmd.enqueuedAt);
        workerDelivery.add(received - sentAt);
        const appliedAt = absoluteNow();
        applyLatency.add(appliedAt - cmd.eventAt);
        // Bound per-block sampling even during command bursts.
        if (!status && waitingToRender.length < BATCH) waitingToRender.push(appliedAt);
    }
    if (cmd.type === "load") loadMaxMs = Math.max(loadMaxMs, performance.now() - start);
    if (status) rejected++;
    if ((status === 4 || status === 5) && !["edit", "clear", "clearAll", "echo"].includes(cmd.type)) throw Error(`P4my ${cmd.type} (${status})`);
    const result = {seq: cmd.seq, epoch, status};
    if (trace && !status) result.applied = [blocks, cmd.type, ...cmd.args];
    return result;
}

function reset(cmd) {
    if (!valid(cmd) || cmd.epoch <= epoch || cmd.seq <= lastCommand || !["load", "panic"].includes(cmd.type)) {
        rejected++;
        send("ack", {results: [{seq: cmd?.seq, epoch: cmd?.epoch, status: "Barreira inválida"}]});
        return;
    }
    epoch = cmd.epoch;
    sequence = 0;
    lastParameterRevision = undefined;
    waitingToRender.length = 0;
    const started = performance.now();
    pcmPort.postMessage({type: "reset", epoch, transition: cmd.type});
    if (cmd.type !== "panic") runtime.check(runtime.command({type: "panic", args: []}), "panic");
    const result = apply(cmd);
    send("ack", {results: [result], epoch, state: readState(), barrierMs: performance.now() - started});
}

onmessage = ({data}) => {
    try {
        if (data.type === "close") {
            stopped = true;
            pcmPort?.close();
            if (runtime) runtime.end();
            send("closed");
        } else if (data.type === "init" && !runtime && !stopped) {
            trace = data.trace === true;
            profile = sameProfile(data.profile);
            runtime = new Runtime(data.module);
            const {sampleRateHz, blockFrames, channels} = runtime.profile;
            if (sampleRateHz !== RATE || blockFrames !== BLOCK || channels !== 2 || data.manifest.abi !== ABI)
                throw Error("Perfil/ABI incompatível");
            runtime.begin();
            const manifest = runtime.manifest();
            if (manifest.sourceSha256 !== data.manifest.sourceSha256 ||
                manifest.romSha256 !== data.manifest.romSha256 ||
                manifest.revision !== data.manifest.revision ||
                manifest.parameterContract.version !== data.manifest.parameterContract?.version ||
                manifest.parameterContract.totalCount !== data.manifest.parameterContract?.totalCount ||
                manifest.parameterContract.patchParameterCount !== data.manifest.parameterContract?.patchParameterCount ||
                manifest.parameterContract.sessionParameterCount !== data.manifest.parameterContract?.sessionParameterCount)
                throw Error("Manifesto e WASM divergentes");
            pcmPort = data.port;
            pcmPort.onmessage = ({data: packet}) => {
                try { render(packet); } catch (error) { fail(error); }
            };
            reset(data.command);
            for (let i = 0; i < profile.blocks; i++) render({pcm: new Int16Array(BLOCK * 2)});
        } else if (!stopped && runtime) {
            if (data.type === "barrier") reset(data.command);
            if (data.type === "batch" && data.commands.length <= BATCH) {
                const received = absoluteNow();
                const results = data.commands.map(cmd => apply(cmd, received, data.sentAt));
                send("ack", {results, batch: true, epoch, state: readState()});
            }
        }
    } catch (error) {
        fail(error);
    }
};
