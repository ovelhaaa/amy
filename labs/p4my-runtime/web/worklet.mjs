import {BLOCK, PcmFifo, RATE, sameProfile, pcmProfile} from "./pcm.mjs";

const FADE_FRAMES = 96;

export class P4myOutput extends AudioWorkletProcessor {
    constructor({processorOptions} = {}) {
        super();
        if (sampleRate !== RATE) throw Error("P4my requer 48000 Hz");
        this.transfer = [null];
        this.profile = processorOptions ? sameProfile(processorOptions.profile) : pcmProfile();
        this.fifo = new PcmFifo(this.profile.blocks, packet => this.recycle(packet));
        this.epoch = 0;
        this.next = 0;
        this.ready = false;
        this.halted = false;
        this.started = false;
        this.frame = 0;
        this.lastL = this.lastR = this.tailL = this.tailR = 0;
        this.fadeOut = this.fadeIn = 0;
        this.delivery = {frame: 0, sentAt: 0};
        this.previousDelivery = null;
        this.previousSentAt = null;
        this.intervalBucketMs = 0.25;
        this.intervalBuckets = new Uint32Array(201); // 0..50 ms in 0.25 ms steps, final bucket >= 50 ms.
        this.intervalCount = 0;
        this.intervalSum = 0;
        this.intervalMin = Infinity;
        this.intervalMax = 0;
        this.intervalSnapshot = {count: 0, mean: 0, p95: 0, p99: 0, min: 0, max: 0};
        this.stats = {epoch: 0, minBuffered: Infinity, maxBuffered: 0, occupancyTotal: 0, occupancySamples: 0, jitterSamples: 0,
            jitterTotal: 0, jitterMax: 0, delivery: null, pcmDeliveryInterval: null, type: "metrics", underruns: 0, missingFrames: 0, overruns: 0,
            frames: 0, rebufferFrames: 0, quantum: 0, buffered: 0, peakL: 0, peakR: 0};
        this.reportAt = RATE / 5;
        this.peakL = 0;
        this.peakR = 0;
        this.readyMessage = {type: "playing", epoch: 0, frame: 0, resetFrame: 0,
            invalidatedFrames: 0, fadeFrames: 0};
        this.port.onmessage = ({data}) => {
            if (data.type === "connect" && !this.pcmPort) {
                this.pcmPort = data.port;
                this.pcmPort.onmessage = ({data: packet}) => this.receive(packet);
            }
        };
    }

    recycle(packet) {
        this.transfer[0] = packet.pcm.buffer;
        this.pcmPort.postMessage(packet, this.transfer);
        this.transfer[0] = null;
    }

    halt(message) {
        this.halted = true;
        this.fifo.reset();
        this.port.postMessage({type: "error", message});
    }

    receive(packet) {
        if (packet.type === "reset") {
            this.readyMessage.invalidatedFrames = this.fifo.frames;
            this.readyMessage.resetFrame = this.frame;
            this.fifo.reset();
            this.epoch = this.stats.epoch = packet.epoch;
            this.previousDelivery = this.stats.delivery = null;
            this.previousSentAt = null;
            this.stats.pcmDeliveryInterval = null;
            const patch = packet.transition === "load";
            this.fadeIn = patch ? FADE_FRAMES : 0;
            this.readyMessage.fadeFrames = this.fadeIn;
            this.fadeOut = patch && (this.lastL || this.lastR) ? FADE_FRAMES : 0;
            this.tailL = this.lastL;
            this.tailR = this.lastR;
            this.lastL = this.lastR = 0;
            this.next = 0;
            this.ready = false;
            this.started = false;
            this.stats.rebufferFrames = 0;
            return;
        }
        if (this.halted || packet.epoch !== this.epoch) {
            this.recycle(packet);
            return;
        }
        if (packet.sequence !== this.next++ || packet.pcm.length !== 2 * BLOCK) {
            this.recycle(packet);
            this.halt("Sequência PCM inválida");
        } else if (!this.fifo.push(packet)) {
            this.stats.overruns++;
            this.recycle(packet);
            this.port.postMessage(this.stats);
            this.halt("FIFO PCM excedido");
        } else {
            const stats = this.stats;
            if (this.fifo.count >= this.profile.primeBlocks) {
                this.ready = true;
                stats.rebufferFrames = 0;
            }
            if (this.ready) stats.maxBuffered = Math.max(stats.maxBuffered, this.fifo.frames);
            if (Number.isFinite(packet.sentAt)) {
                // Frame clock is quantized to render quanta. Exclude the priming burst.
                if (this.started && this.previousDelivery !== null) {
                    const deviation = Math.abs(this.frame - this.previousDelivery - BLOCK);
                    stats.jitterTotal += deviation;
                    stats.jitterSamples++;
                    stats.jitterMax = Math.max(stats.jitterMax, deviation);
                }
                if (this.started && this.previousSentAt !== null) {
                    const intervalMs = packet.sentAt - this.previousSentAt;
                    if (intervalMs >= 0 && Number.isFinite(intervalMs)) {
                        this.intervalCount++;
                        this.intervalSum += intervalMs;
                        if (intervalMs < this.intervalMin) this.intervalMin = intervalMs;
                        if (intervalMs > this.intervalMax) this.intervalMax = intervalMs;
                        const bucket = Math.floor(intervalMs / this.intervalBucketMs);
                        this.intervalBuckets[bucket >= 200 ? 200 : bucket]++;
                    }
                }
                this.previousDelivery = this.started ? this.frame : null;
                this.previousSentAt = this.started ? packet.sentAt : null;
                if (packet.sequence % 32 === 0) {
                    this.delivery.frame = this.frame;
                    this.delivery.sentAt = packet.sentAt;
                    stats.delivery = this.delivery;
                }
            }
        }
    }

    process(_inputs, outputs) {
        const stereo = outputs[0];
        if (!stereo?.length || this.halted) return true;
        const left = stereo[0], right = stereo[1];
        if (stereo.length !== 2 || left.length !== right.length) {
            this.halt("Saída estéreo indisponível");
            return true;
        }
        const stats = this.stats;
        if (typeof currentFrame === "number") this.frame = currentFrame;
        stats.quantum = left.length;
        const count = this.ready ? this.fifo.read(left, right) : 0;
        if (this.ready) {
            const buffered = this.fifo.frames;
            stats.minBuffered = Math.min(stats.minBuffered, buffered);
            stats.occupancyTotal += buffered;
            stats.occupancySamples++;
        }
        if (this.ready && count < left.length) {
            stats.underruns++;
            this.ready = false; // Re-prime after underrun.
            left.fill(0, count);
            right.fill(0, count);
        }
        if ((this.started || count) && count < left.length) {
            stats.missingFrames += left.length - count;
            stats.rebufferFrames += left.length - count;
        }
        if (count && !this.started) {
            this.started = true;
            this.readyMessage.epoch = this.epoch;
            this.readyMessage.frame = this.frame;
            this.port.postMessage(this.readyMessage);
        }
        stats.frames += count;
        for (let i = 0; i < count && this.fadeIn; i++) {
            const gain = 1 - --this.fadeIn / FADE_FRAMES;
            left[i] *= gain;
            right[i] *= gain;
        }
        for (let i = 0; i < left.length && this.fadeOut; i++) {
            const gain = --this.fadeOut / FADE_FRAMES;
            left[i] += this.tailL * gain;
            right[i] += this.tailR * gain;
        }
        this.lastL = left[left.length - 1];
        this.lastR = right[right.length - 1];
        for (let i = 0; i < count; i++) {
            this.peakL = Math.max(this.peakL, Math.abs(left[i]));
            this.peakR = Math.max(this.peakR, Math.abs(right[i]));
        }
        this.reportAt -= left.length;
        if (this.reportAt <= 0) {
            this.reportAt += RATE / 5;
            stats.buffered = this.fifo.frames;
            stats.peakL = this.peakL;
            stats.peakR = this.peakR;
            this.peakL = this.peakR = 0;
            if (this.intervalCount) {
                const snap = this.intervalSnapshot;
                snap.count = this.intervalCount;
                snap.mean = this.intervalSum / this.intervalCount;
                snap.min = this.intervalMin;
                snap.max = this.intervalMax;
                snap.p95 = this.intervalPercentile(0.95);
                snap.p99 = this.intervalPercentile(0.99);
                stats.pcmDeliveryInterval = snap;
            }
            this.port.postMessage(stats);
            stats.delivery = null;
        }
        this.frame += left.length;
        return true;
    }

    intervalPercentile(fraction) {
        const target = Math.ceil(this.intervalCount * fraction);
        let acc = 0;
        for (let i = 0; i < this.intervalBuckets.length; i++) {
            acc += this.intervalBuckets[i];
            if (acc >= target) {
                return i === 200 ? this.intervalMax : Math.min(this.intervalMax, (i + 1) * this.intervalBucketMs);
            }
        }
        return this.intervalMax;
    }
}

registerProcessor("p4my-output", P4myOutput);
