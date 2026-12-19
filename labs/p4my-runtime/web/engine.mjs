import {CommandQueue, isRelease} from "./protocol.mjs";
import {RATE, pcmProfile, framesToMs} from "./pcm.mjs";
import {absoluteNow, audioClock, Samples, TimingStats} from "./timing.mjs";
import {ABI, PARAMETER_CONTRACT_VERSION} from "./runtime.mjs";

const label = {
    1: "Runtime indisponível", 2: "Valor fora do domínio", 3: "Recurso indisponível no patch",
    4: "Falha do engine", 5: "Capacidade do runtime excedida", 6: "Registro V2 inválido"
};

export function applyParameterUpdate(current, state) {
    if (!state) return {snapshot: current, changedIndices: null};
    if (state.parameterMode === "full" && Array.isArray(state.parameters)) {
        const snapshot = state.parameters.slice();
        return {snapshot, changedIndices: snapshot.map((_, i) => i)};
    }
    if (state.parameterMode === "delta" && Array.isArray(state.parameterDelta) && Array.isArray(current)) {
        const snapshot = current.slice();
        const changedIndices = [];
        for (const [index, entry] of state.parameterDelta) {
            if (index >= 0 && index < snapshot.length) {
                snapshot[index] = entry;
                changedIndices.push(index);
            }
        }
        return {snapshot, changedIndices};
    }
    if (Array.isArray(state.parameters)) {
        const snapshot = state.parameters.slice();
        return {snapshot, changedIndices: snapshot.map((_, i) => i)};
    }
    return {snapshot: current, changedIndices: null};
}

export function validateManifest(manifest) {
    if (!manifest || manifest.abi !== ABI) throw Error("Versão de assets incompatível");
    const contract = manifest.parameterContract;
    if (!contract || contract.version !== PARAMETER_CONTRACT_VERSION || !Array.isArray(contract.descriptors)) {
        throw Error("Versão do Parameter Contract incompatível");
    }
    const patchCount = contract.descriptors.filter(d => d.scope === "patch").length;
    const sessionCount = contract.descriptors.filter(d => d.scope === "session").length;
    if (contract.totalCount !== undefined && contract.totalCount !== contract.descriptors.length) {
        throw Error("Contagem total do Parameter Contract divergente");
    }
    if (contract.patchParameterCount !== undefined && contract.patchParameterCount !== patchCount) {
        throw Error("Contagem de parâmetros de patch divergente");
    }
    if (contract.sessionParameterCount !== undefined && contract.sessionParameterCount !== sessionCount) {
        throw Error("Contagem de parâmetros de sessão divergente");
    }
    if (patchCount !== manifest.profile?.parameterCount ||
        patchCount + sessionCount !== contract.descriptors.length) {
        throw Error("Manifesto de capacidades inconsistente com o perfil");
    }
    return manifest;
}

export async function loadAssets(baseUrl = import.meta.url) {
    const response = await fetch(new URL("./build.json", baseUrl));
    if (!response.ok) throw Error(`Manifesto HTTP ${response.status}`);
    return validateManifest(await response.json());
}

async function loadModule(manifest, signal) {
    const response = await fetch(new URL("./p4my.wasm", import.meta.url), {signal});
    if (!response.ok) throw Error(`WASM HTTP ${response.status}`);
    const bytes = await response.arrayBuffer();
    const digest = [...new Uint8Array(await crypto.subtle.digest("SHA-256", bytes))]
        .map(n => n.toString(16).padStart(2, "0")).join("");
    if (digest !== manifest.wasmSha256) throw Error("WASM e manifesto de builds diferentes");
    return WebAssembly.compile(bytes);
}

export class Engine {
    constructor(report) {
        this.report = report;
        this.phase = "Parado";
        this.epoch = 0;
        this.seq = 0;
        this.dropped = 0;
        this.recoveries = 0;
        this.parameterSnapshot = null;
        this.pendingRequests = new Map();
        this.mainPostMessageMs = new TimingStats(0.02, 500);
        this.ackDeliveryMs = new TimingStats(0.05, 500);
        this.longTasks = {count: 0, totalMs: 0, maxMs: 0};
        this.lastWorkerComm = null;
        this.lastPcmInterval = null;
        this.queue = new CommandQueue((cmd, reason) => this.reject(cmd, reason));
    }

    startLongTaskObserver(session) {
        if (typeof PerformanceObserver !== "function") return;
        try {
            const observer = new PerformanceObserver(list => {
                for (const entry of list.getEntries()) {
                    const dur = entry.duration;
                    if (Number.isFinite(dur) && dur >= 0) {
                        this.longTasks.count++;
                        this.longTasks.totalMs += dur;
                        if (dur > this.longTasks.maxMs) this.longTasks.maxMs = dur;
                    }
                }
            });
            observer.observe({entryTypes: ["longtask"]});
            session.longTaskObserver = observer;
        } catch { /* longtask entryType may be unavailable in some environments. */ }
    }

    settleRequest(seq, outcome) {
        const pending = this.pendingRequests.get(seq);
        if (!pending) return;
        clearTimeout(pending.timer);
        this.pendingRequests.delete(seq);
        pending.resolve(outcome);
    }

    rejectPendingRequests(reason) {
        for (const [seq, pending] of this.pendingRequests) {
            clearTimeout(pending.timer);
            pending.resolve({seq, epoch: this.epoch, status: reason, v2Bytes: null});
        }
        this.pendingRequests.clear();
    }

    saveV2(timeoutMs = 3000) {
        return this.requestCommand("saveV2", [], timeoutMs);
    }

    restoreV2(bytes, timeoutMs = 3000) {
        if (!(bytes instanceof Uint8Array)) {
            return Promise.resolve({seq: undefined, epoch: this.epoch, status: "Registro V2 inválido"});
        }
        return this.requestCommand("restoreV2", [], timeoutMs, {bytes: bytes.slice()});
    }

    requestCommand(type, args, timeoutMs = 3000, extra = {}) {
        if (!this.accepting) {
            return Promise.resolve({seq: undefined, epoch: this.epoch, status: "Runtime indisponível"});
        }
        return new Promise(resolve => {
            const enqueuedAt = absoluteNow();
            const command = {type, args, ...extra, seq: ++this.seq, epoch: this.epoch, eventAt: enqueuedAt, enqueuedAt};
            if (!this.queue.push(command)) {
                resolve({seq: command.seq, epoch: command.epoch, status: "Fila cheia"});
                return;
            }
            const timer = setTimeout(() => {
                if (this.pendingRequests.has(command.seq)) {
                    this.pendingRequests.delete(command.seq);
                    resolve({seq: command.seq, epoch: command.epoch, status: "Tempo limite aguardando confirmação"});
                }
            }, timeoutMs);
            this.pendingRequests.set(command.seq, {resolve, timer});
            if (!this.scheduled) {
                this.scheduled = true;
                queueMicrotask(() => {
                    this.scheduled = false;
                    this.pump();
                });
            }
        });
    }

    getCommunicationMetrics() {
        return {
            worker: this.lastWorkerComm,
            mainPostMessageMs: this.mainPostMessageMs.snapshot(),
            ackDeliveryMs: this.ackDeliveryMs.snapshot(),
            pcmDeliveryIntervalMs: this.lastPcmInterval,
            longTasks: {...this.longTasks}
        };
    }

    status(value) {
        this.phase = value;
        this.report("phase", value);
    }

    reject(command, message) {
        this.dropped++;
        this.settleRequest(command?.seq, {...command, status: message, v2Bytes: null});
        this.report("result", {...command, status: message});
    }

    async start(manifest, patch, profileId, {trace = false} = {}) {
        if (this.session || this.closing) return;
        if (!globalThis.isSecureContext || !globalThis.AudioContext || !globalThis.AudioWorkletNode ||
            !globalThis.WebAssembly || !globalThis.Worker) {
            this.report("error", "Use um navegador com WebAudio, WASM e Workers via HTTPS ou localhost");
            return;
        }
        let profile;
        try { profile = pcmProfile(profileId); }
        catch (error) { this.report("error", error.message); return; }
        const session = {inFlight: null, abort: new AbortController(), initialPatch: patch, profile,
            delivery: new Samples()};
        this.session = session;
        this.mainPostMessageMs.reset();
        this.ackDeliveryMs.reset();
        this.longTasks = {count: 0, totalMs: 0, maxMs: 0};
        this.lastWorkerComm = null;
        this.lastPcmInterval = null;
        this.startLongTaskObserver(session);
        this.status("Iniciando");
        session.timer = setTimeout(() => {
            if (this.session === session) this.fail("Tempo limite ao inicializar o áudio");
        }, 10000);
        try {
            const context = session.context = new AudioContext({sampleRate: RATE, latencyHint: "interactive"});
            this.report("rate", context.sampleRate);
            if (context.sampleRate !== RATE) throw Error(`Taxa negociada: ${context.sampleRate} Hz. P4my requer 48000 Hz.`);
            const [module] = await Promise.all([loadModule(manifest, session.abort.signal),
                context.audioWorklet.addModule(new URL("./worklet.mjs", import.meta.url)), context.resume()]);
            if (this.session !== session) return;
            const channel = new MessageChannel();
            const worker = session.worker = new Worker(new URL("./worker.mjs", import.meta.url), {type: "module"});
            const node = session.node = new AudioWorkletNode(context, "p4my-output", {
                numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2],
                processorOptions: {profile}
            });
            session.gain = context.createGain();
            session.gain.gain.value = 0;
            node.connect(session.gain).connect(context.destination);
            const fail = message => { if (this.session === session) this.fail(message); };
            worker.onerror = event => { event.preventDefault(); fail(event.message || "Falha no Worker"); };
            worker.onmessageerror = () => fail("Mensagem do Worker inválida");
            node.addEventListener("processorerror", () => fail("Falha no AudioWorklet"));
            node.port.onmessage = ({data}) => {
                if (this.session !== session) return;
                if (data.type === "playing" && data.epoch === this.epoch) {
                    session.primed = true;
                    session.pcmStart = data;
                    this.confirmPlaying(session);
                }
                if (data.type === "metrics" && data.epoch === this.epoch) {
                    if (data.pcmDeliveryInterval) this.lastPcmInterval = data.pcmDeliveryInterval;
                    if (data.delivery && context.state === "running") {
                        const estimated = audioClock(context) + framesToMs(data.delivery.frame) - data.delivery.sentAt;
                        // The render clock is sampled at quantum granularity. Keep signed
                        // residuals within a quantum as zero and discard stale correlations.
                        if (estimated >= -framesToMs(data.quantum)) session.delivery.add(Math.max(0, estimated));
                    }
                    this.report("metrics", {...data, transportEstimate: session.delivery.snapshot(),
                        comm: this.getCommunicationMetrics()});
                    if (data.rebufferFrames >= RATE) fail("Fluxo PCM interrompido por mais de um segundo");
                }
                if (data.type === "error") fail(data.message);
            };
            worker.onmessage = ({data}) => {
                if (this.session === session) this.receive(data);
            };
            context.onstatechange = () => {
                if (this.session !== session) return;
                if (context.state === "closed") fail("AudioContext encerrado");
                else if (context.state !== "running") {
                    this.barrier("panic", [], "Suspenso");
                } else {
                    this.confirmPlaying(session);
                }
            };
            const command = this.prepareBarrier("load", [session.initialPatch], "Iniciando");
            node.port.postMessage({type: "connect", port: channel.port1}, [channel.port1]);
            worker.postMessage({type: "init", manifest, module, port: channel.port2, command, profile, trace}, [channel.port2]);
            this.watch(session);
        } catch (error) {
            if (this.session === session) this.fail(error.message);
        }
    }

    watch(session) {
        clearTimeout(session.timer);
        if (session.context.state !== "running") return;
        session.timer = setTimeout(() => {
            if (this.session === session && (!session.applied || !session.primed) &&
                session.context.state === "running") this.fail("O runtime não entregou PCM");
        }, 5000);
    }

    confirmPlaying(session) {
        if (session.context.state !== "running") return;
        if (!session.applied || !session.primed) {
            this.watch(session);
            return;
        }
        if (session.waitingPanic || session.waitingPatch || session.confirmed === this.epoch) return;
        clearTimeout(session.timer);
        session.confirmed = this.epoch;
        const {gain, context} = session;
        gain.gain.setTargetAtTime(1, context.currentTime, 0.003);
        this.status("Ativo");
        if (session.barrier?.type === "load") {
            const pcm = session.pcmStart;
            this.report("transition", {epoch: this.epoch, ackMs: session.ackMs,
                readyMs: performance.now() - session.barrier.requestedAt, workerMs: session.barrierMs,
                invalidatedFrames: pcm?.invalidatedFrames, primingMs: pcm ? framesToMs(pcm.frame - pcm.resetFrame) : null,
                gainRampMs: pcm ? framesToMs(pcm.fadeFrames) : null});
        }
    }

    receive(data) {
        if (data.type === "error") {
            if (data.state) this.report("state", data.state);
            this.fail(data.state?.oom ? `${data.message} · OOM ${data.state.oom}` : data.message);
            return;
        }
        if (Number.isFinite(data.sentAt)) {
            this.ackDeliveryMs.add(Math.max(0, absoluteNow() - data.sentAt));
        }
        const session = this.session;
        if (data.type === "ack") {
            if (data.batch && session.inFlight && data.results[0]?.seq === session.inFlight.seq &&
                data.results[0]?.epoch === session.inFlight?.epoch) session.inFlight = null;
            if (data.epoch === this.epoch) {
                if (data.state) {
                    const updated = applyParameterUpdate(this.parameterSnapshot, data.state);
                    this.parameterSnapshot = updated.snapshot;
                    if (updated.changedIndices) {
                        data.state.parameters = this.parameterSnapshot;
                        data.state.changedIndices = updated.changedIndices;
                    }
                    this.report("state", data.state);
                }
                for (const result of data.results) {
                    if (result.epoch === this.epoch) {
                        const formatted = {...result, status: label[result.status] || result.status};
                        this.settleRequest(result.seq, formatted);
                        this.report("result", formatted);
                    }
                }
                const result = data.results.find(result => result.seq === session.barrier?.seq);
                if (result) {
                    if (result.status && session.barrier.type === "panic") {
                        this.fail(String(result.status));
                        return;
                    }
                    session.applied = true;
                    session.ackMs = performance.now() - session.barrier.requestedAt;
                    session.barrierMs = data.barrierMs;
                    if (!session.waitingPanic && !session.waitingPatch) this.confirmPlaying(session);
                }
            }
            this.pump();
        } else if (data.type === "state" && data.epoch === this.epoch) {
            if (data.comm) this.lastWorkerComm = data.comm;
            if (data.state) {
                const updated = applyParameterUpdate(this.parameterSnapshot, data.state);
                this.parameterSnapshot = updated.snapshot;
                if (updated.changedIndices) {
                    data.state.parameters = this.parameterSnapshot;
                    data.state.changedIndices = updated.changedIndices;
                }
                this.report("state", data.state);
            }
            this.report("timing", {...data, comm: this.getCommunicationMetrics()});
        }
    }

    prepareBarrier(type, args, phase, requestedAt = performance.now()) {
        this.epoch++;
        this.parameterSnapshot = null;
        this.rejectPendingRequests("Geração invalidada");
        this.queue.clear();
        const session = this.session;
        session.primed = session.applied = false;
        const command = session.barrier = {type, args, requestedAt, seq: ++this.seq, epoch: this.epoch};
        const {gain, context} = session;
        if (type === "panic") {
            gain.gain.cancelScheduledValues(context.currentTime);
            gain.gain.setValueAtTime(0, context.currentTime);
        }
        this.report("reset", command);
        this.status(phase);
        return command;
    }

    barrier(type, args, phase, requestedAt = performance.now()) {
        const session = this.session;
        if (!session?.worker) return;
        // Keep Panic latched independently of the latest requested patch.
        if (!session.applied && session.barrier) {
            if (type === "panic") {
                session.waitingPanic = {type, args, phase, requestedAt};
                const {gain, context} = session;
                gain.gain.cancelScheduledValues(context.currentTime);
                gain.gain.setValueAtTime(0, context.currentTime);
                this.queue.clear();
                this.report("reset", session.barrier);
                this.status(phase);
            } else {
                if (session.waitingPatch) this.reject(session.waitingPatch, "Substituído por uma transição mais recente");
                session.waitingPatch = {type, args, phase, requestedAt};
            }
            return;
        }
        const command = this.prepareBarrier(type, args, phase, requestedAt);
        session.worker.postMessage({type: "barrier", command});
        this.watch(session);
        return command.seq;
    }

    patch(id) {
        if (!this.session) return;
        if (!this.session.worker) this.session.initialPatch = id;
        else return this.barrier("load", [id], "Carregando patch");
    }
    panic() { return this.barrier("panic", [], "Limpando notas"); }

    get accepting() {
        return this.phase === "Ativo" && this.session?.context.state === "running";
    }

    command(type, ...args) { return this.commandAt(performance.now(), type, ...args); }

    commandAt(timestamp, type, ...args) {
        if (type === "panic") return this.panic();
        if (type === "load") return this.patch(args[0]);
        if (!this.accepting) return;
        const enqueuedAt = absoluteNow();
        const eventAt = Math.min(enqueuedAt, performance.timeOrigin + timestamp);
        const command = {type, args, seq: ++this.seq, epoch: this.epoch, eventAt, enqueuedAt};
        if (!this.queue.push(command)) {
            if (isRelease(command)) {
                this.recoveries++;
                this.panic();
                this.reportQueue();
            }
            return;
        }
        if (!this.scheduled) {
            this.scheduled = true;
            queueMicrotask(() => {
                this.scheduled = false;
                this.pump();
            });
        }
        return command.seq;
    }

    pump() {
        const session = this.session;
        if (!session) return;
        if (session.applied) {
            const waiting = session.waitingPanic || session.waitingPatch;
            if (waiting) {
                if (session.waitingPanic) session.waitingPanic = null;
                else session.waitingPatch = null;
                const {type, args, phase, requestedAt} = waiting;
                this.barrier(type, args, session.context.state === "running" ? phase : "Suspenso", requestedAt);
            }
        }
        if (!session.inFlight && this.accepting && this.queue.pending.length) {
            const commands = this.queue.take();
            session.inFlight = {...commands[0], count: commands.length};
            const sendStart = performance.now();
            session.worker.postMessage({type: "batch", commands, sentAt: absoluteNow()});
            this.mainPostMessageMs.add(performance.now() - sendStart);
        }
        this.reportQueue();
    }

    reportQueue() {
        this.report("queue", {pending: this.queue.pending.length + (this.session?.inFlight?.count ?? 0),
            dropped: this.dropped, recoveries: this.recoveries});
    }

    fail(message) {
        this.stop("Erro");
        this.report("error", message);
    }

    stop(phase = "Parado") {
        if (this.closing) return this.closing;
        const session = this.session;
        if (!session) return;
        this.session = null;
        session.abort.abort();
        session.longTaskObserver?.disconnect();
        clearTimeout(session.timer);
        this.epoch++;
        this.parameterSnapshot = null;
        this.rejectPendingRequests("Sessão encerrada");
        this.queue.clear();
        this.report("reset");
        session.node?.disconnect();
        session.node?.port.close();
        const closeWorker = new Promise(resolve => {
            if (!session.worker) { resolve(); return; }
            const timer = setTimeout(resolve, 500);
            session.worker.onmessage = ({data}) => {
                if (data.type === "closed") {
                    clearTimeout(timer);
                    resolve();
                }
            };
            session.worker.postMessage({type: "close"});
        }).finally(() => session.worker?.terminate());
        // The old graph is disconnected and its Worker is terminated even if
        // the browser audio backend stalls while releasing the AudioContext.
        let closeTimer;
        const closeContext = Promise.race([
            Promise.resolve().then(() => session.context?.close()),
            new Promise(resolve => { closeTimer = setTimeout(resolve, 1500); })
        ]).finally(() => clearTimeout(closeTimer));
        this.closing = Promise.allSettled([closeWorker, closeContext]).then(() => {
            this.closing = null;
            this.report("closed");
        });
        this.status(phase);
        return this.closing;
    }
}
