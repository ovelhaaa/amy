import {ABI, Runtime} from "./runtime.mjs";
import {BLOCK, RATE, sameProfile} from "./pcm.mjs";
import {absoluteNow, Samples, TimingStats} from "./timing.mjs";
import {BATCH, FM_ALGORITHM_PARAM_ID, valid} from "./protocol.mjs";

let runtime, pcmPort, profile, lastParameterRevision, lastParameters = null, trace;
const dispatch = new Samples(), queue = new Samples(), workerDelivery = new Samples();
const dispatchToSend = new Samples(), applyLatency = new Samples(), appliedToRender = new Samples();
const dspRenderStats = new TimingStats(0.02, 1000);
const commandApplyStats = new TimingStats(0.02, 500);
const parameterReadStats = new TimingStats(0.02, 500);
const snapshotBuildStats = new TimingStats(0.02, 500);
const postMessageStats = new TimingStats(0.02, 500);
const serialization = {
    fullSnapshots: 0,
    deltaSnapshots: 0,
    skippedSnapshots: 0,
    totalEntriesSent: 0,
    lastPayloadEntries: 0
};
let waitingToRender = [];
let epoch = 0, sequence = 0, lastCommand = 0, blocks = 0, rejected = 0, stopped = false;
let sumMs = 0, maxMs = 0, loadMaxMs = 0;

function send(type, fields = {}, transfer = undefined) {
    const start = performance.now();
    const payload = {type, sentAt: absoluteNow(), ...fields};
    if (transfer?.length) postMessage(payload, transfer);
    else postMessage(payload);
    postMessageStats.add(performance.now() - start);
}

function sameParamState(a, b) {
    if (a === b) return true;
    if (!a || !b) return false;
    return a.original === b.original &&
        a.applied === b.applied &&
        a.manual === b.manual &&
        a.overridden === b.overridden &&
        a.options === b.options;
}

function readState({forceFull = false, touchedIds = null} = {}) {
    const buildStart = performance.now();
    const state = runtime.state();
    const revision = [state.patchRevision, state.editRevision, state.fxRevision, state.echo?.[0]].join();
    if (state.patchState !== 0) {
        snapshotBuildStats.add(performance.now() - buildStart);
        return state;
    }
    const needsRead = forceFull || !lastParameters || revision !== lastParameterRevision || (touchedIds && touchedIds.size > 0);
    if (!needsRead) {
        serialization.skippedSnapshots++;
        serialization.lastPayloadEntries = 0;
        snapshotBuildStats.add(performance.now() - buildStart);
        return state;
    }
    const readStart = performance.now();
    if (forceFull || !lastParameters || !touchedIds || touchedIds.size === 0) {
        const full = runtime.parameterState();
        parameterReadStats.add(performance.now() - readStart);
        lastParameters = full;
        lastParameterRevision = revision;
        state.parameterMode = "full";
        state.parameters = full;
        serialization.fullSnapshots++;
        serialization.totalEntriesSent += full.length;
        serialization.lastPayloadEntries = full.length;
    } else {
        const entries = runtime.parameterStateFor(touchedIds);
        parameterReadStats.add(performance.now() - readStart);
        const delta = [];
        for (const [index, next] of entries) {
            if (!sameParamState(lastParameters[index], next)) {
                lastParameters[index] = next;
                delta.push([index, next]);
            }
        }
        lastParameterRevision = revision;
        if (delta.length) {
            state.parameterMode = "delta";
            state.parameterDelta = delta;
            serialization.deltaSnapshots++;
            serialization.totalEntriesSent += delta.length;
            serialization.lastPayloadEntries = delta.length;
        } else {
            state.parameterMode = "none";
            serialization.skippedSnapshots++;
            serialization.lastPayloadEntries = 0;
        }
    }
    snapshotBuildStats.add(performance.now() - buildStart);
    return state;
}

function workerMetrics() {
    const render = dspRenderStats.snapshot();
    return {
        timing: {
            blocks,
            mean: blocks ? sumMs / blocks : 0,
            p95: render?.p95 ?? 0,
            p99: render?.p99 ?? 0,
            max: maxMs,
            loadMax: loadMaxMs
        },
        comm: {
            dspRenderMs: render,
            commandApplyMs: commandApplyStats.snapshot(),
            parameterReadMs: parameterReadStats.snapshot(),
            snapshotBuildMs: snapshotBuildStats.snapshot(),
            postMessageMs: postMessageStats.snapshot(),
            serialization: {...serialization}
        },
        flow: {
            dispatch: dispatch.snapshot(),
            dispatchToSend: dispatchToSend.snapshot(),
            queue: queue.snapshot(),
            workerDelivery: workerDelivery.snapshot(),
            apply: applyLatency.snapshot(),
            appliedToRender: appliedToRender.snapshot()
        }
    };
}

function render(packet) {
    if (stopped) return;
    const start = performance.now();
    packet.pcm.set(runtime.render());
    const elapsed = performance.now() - start;
    blocks++;
    sumMs += elapsed;
    if (elapsed > maxMs) maxMs = elapsed;
    dspRenderStats.add(elapsed);
    packet.epoch = epoch;
    packet.sequence = sequence++;
    packet.sentAt = absoluteNow();
    for (const applied of waitingToRender) appliedToRender.add(packet.sentAt - applied);
    waitingToRender.length = 0;
    pcmPort.postMessage(packet, [packet.pcm.buffer]);
    if (blocks % 32 === 0) {
        const metrics = workerMetrics();
        send("state", {
            epoch,
            state: readState(),
            ...metrics,
            renderedFrames: blocks * BLOCK,
            rejected,
            memory: runtime.w.memory.buffer.byteLength
        });
    }
}

function fail(error) {
    if (stopped) return;
    stopped = true;
    send("error", {message: String(error), state: runtime?.state()});
    pcmPort?.close();
}

function noteTouched(cmd, touchedIds) {
    if (cmd.type === "clearAll" || cmd.type === "restoreV2" || cmd.type === "state" || cmd.type === "load" || cmd.type === "panic") {
        return true;
    }
    if (cmd.type === "edit" || cmd.type === "clear") {
        const id = cmd.args[0];
        if (id === FM_ALGORITHM_PARAM_ID) return true;
        touchedIds.add(id);
        if (id === 0) {
            touchedIds.add(51);
            touchedIds.add(54);
        }
    } else if (cmd.type === "echo") {
        touchedIds.add(64);
        touchedIds.add(65);
        touchedIds.add(66);
    }
    return false;
}

function apply(cmd, received, sentAt, touchedIds, transferList) {
    if (!valid(cmd) || cmd.epoch !== epoch || cmd.seq <= lastCommand) {
        rejected++;
        return {result: {seq: cmd?.seq, epoch: cmd?.epoch, status: "Geração ou comando inválido"}, forceFull: false};
    }
    lastCommand = cmd.seq;
    const start = performance.now();
    let status, v2Bytes = null;
    if (cmd.type === "saveV2") {
        const saved = runtime.saveOverridesV2();
        status = saved.status;
        if (status === 0 && saved.bytes) {
            v2Bytes = saved.bytes;
            transferList?.push(v2Bytes.buffer);
        }
    } else if (cmd.type === "restoreV2") {
        status = runtime.restoreOverridesV2(cmd.bytes instanceof Uint8Array ? cmd.bytes : new Uint8Array(cmd.bytes || []));
    } else {
        status = runtime.command(cmd);
    }
    const elapsed = performance.now() - start;
    commandApplyStats.add(elapsed);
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
    if (cmd.type === "load") loadMaxMs = Math.max(loadMaxMs, elapsed);
    if (status) rejected++;
    if ((status === 4 || status === 5) && !["edit", "clear", "clearAll", "echo", "saveV2", "restoreV2"].includes(cmd.type)) {
        throw Error(`P4my ${cmd.type} (${status})`);
    }
    const forceFull = !status && touchedIds ? noteTouched(cmd, touchedIds) : false;
    const result = {seq: cmd.seq, epoch, status};
    if (v2Bytes) result.v2Bytes = v2Bytes;
    if (trace && !status && cmd.type !== "saveV2" && cmd.type !== "restoreV2") {
        result.applied = [blocks, cmd.type, ...cmd.args];
    }
    return {result, forceFull};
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
    lastParameters = null;
    waitingToRender.length = 0;
    const started = performance.now();
    pcmPort.postMessage({type: "reset", epoch, transition: cmd.type});
    if (cmd.type !== "panic") runtime.check(runtime.command({type: "panic", args: []}), "panic");
    const {result} = apply(cmd);
    send("ack", {
        results: [result],
        epoch,
        state: readState({forceFull: true}),
        barrierMs: performance.now() - started
    });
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
                const touchedIds = new Set();
                const transferList = [];
                let forceFull = false;
                const results = data.commands.map(cmd => {
                    const outcome = apply(cmd, received, data.sentAt, touchedIds, transferList);
                    if (outcome.forceFull) forceFull = true;
                    return outcome.result;
                });
                const readOpts = forceFull ? {forceFull: true} : (touchedIds.size ? {touchedIds} : {});
                const state = readState(readOpts);
                send("ack", {results, batch: true, epoch, state}, transferList);
            }
        }
    } catch (error) {
        fail(error);
    }
};
