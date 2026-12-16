export const RATE = 48000;
export const BLOCK = 256;
export const CHANNELS = 2;
export const POOL = 8;

export class PcmFifo {
    constructor(capacity, recycle) {
        this.slots = new Array(capacity);
        this.recycle = recycle;
        this.capacity = capacity;
        this.head = 0;
        this.count = 0;
        this.offset = 0;
    }

    push(block) {
        if (this.count === this.capacity) return false;
        this.slots[(this.head + this.count++) % this.capacity] = block;
        return true;
    }

    pop() {
        const slot = this.head;
        const block = this.slots[slot];
        this.slots[slot] = undefined;
        this.head = (slot + 1) % this.capacity;
        this.count--;
        this.offset = 0;
        this.recycle(block);
    }

    reset() {
        while (this.count) this.pop();
    }

    read(left, right) {
        let written = 0;
        while (written < left.length && this.count) {
            const pcm = this.slots[this.head].pcm;
            const length = Math.min(BLOCK - this.offset, left.length - written);
            let source = 2 * this.offset;
            const end = written + length;
            while (written < end) {
                left[written] = pcm[source++] / 32768;
                right[written++] = pcm[source++] / 32768;
            }
            this.offset += length;
            if (this.offset === BLOCK) this.pop();
        }
        return written;
    }
}
