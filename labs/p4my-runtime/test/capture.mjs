// Qualification tap after the session gain. The connected output stays silent.
class Capture extends AudioWorkletProcessor {
    constructor() {
        super();
        this.samples = new Float32Array(4096);
        this.offset = 0;
        this.start = 0;
    }

    process([channels]) {
        const left = channels?.[0];
        if (!left) return true;
        for (let index = 0; index < left.length; index++) {
            if (!this.offset) this.start = currentFrame + index;
            this.samples[this.offset++] = left[index];
            if (this.offset === this.samples.length) {
                this.port.postMessage({frame: this.start, samples: this.samples});
                this.offset = 0;
            }
        }
        return true;
    }
}

registerProcessor("p4my-qualification-capture", Capture);
