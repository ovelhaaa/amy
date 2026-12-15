import {BLOCK, POOL, PcmFifo, RATE} from "./pcm.mjs";

export class P4myOutput extends AudioWorkletProcessor {
    constructor() {
        super();
        if (sampleRate !== RATE) throw Error("P4my requer 48000 Hz");
        this.transfer = [null];
        this.fifo = new PcmFifo(POOL, packet => this.recycle(packet));
        this.epoch = 0;
        this.next = 0;
        this.ready = false;
        this.halted = false;
        this.started = false;
        this.stats = {type: "metrics", underruns: 0, missingFrames: 0, overruns: 0,
            frames: 0, rebufferFrames: 0, quantum: 0, buffered: 0, peakL: 0, peakR: 0};
        this.reportAt = RATE / 5;
        this.peakL = 0;
        this.peakR = 0;
        this.readyMessage = {type: "playing", epoch: 0};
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

    halt(message, report = true) {
        this.halted = true;
        this.fifo.reset();
        if (report) this.port.postMessage({type: "error", message});
    }

    receive(packet) {
        if (packet.type === "reset") {
            this.fifo.reset();
            this.epoch = packet.epoch;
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
        } else if (this.fifo.count === POOL) {
            this.ready = true;
            this.stats.rebufferFrames = 0;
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
        stats.quantum = left.length;
        const count = this.ready ? this.fifo.read(left, right) : 0;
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
            this.port.postMessage(this.readyMessage);
        }
        stats.frames += count;
        for (let i = 0; i < count; i++) {
            this.peakL = Math.max(this.peakL, Math.abs(left[i]));
            this.peakR = Math.max(this.peakR, Math.abs(right[i]));
        }
        this.reportAt -= left.length;
        if (this.reportAt <= 0) {
            this.reportAt += RATE / 5;
            stats.buffered = this.fifo.count * BLOCK - this.fifo.offset;
            stats.peakL = this.peakL;
            stats.peakR = this.peakR;
            this.peakL = this.peakR = 0;
            this.port.postMessage(stats);
        }
        return true;
    }
}

registerProcessor("p4my-output", P4myOutput);
