export const RATE = 48000;
export const BLOCK = 256;
export const CHANNELS = 2;
export const DEFAULT_PROFILE = "safe";
export const PROFILES = Object.freeze(Object.fromEntries(
    [["performance", 2], ["balanced", 4], ["relaxed", 6], ["safe", 8]].map(([id, blocks]) =>
        [id, Object.freeze({id, blocks, primeBlocks: blocks, frames: blocks * BLOCK})])
));

export function pcmProfile(id = DEFAULT_PROFILE) {
    if (!Object.hasOwn(PROFILES, id)) throw Error("Perfil PCM inválido");
    return PROFILES[id];
}

export function sameProfile(config) {
    const profile = pcmProfile(config?.id);
    if (config?.blocks !== profile.blocks || config.primeBlocks !== profile.primeBlocks ||
        config.frames !== profile.frames) throw Error("Configuração PCM divergente");
    return profile;
}

export const framesToMs = frames => frames * 1000 / RATE;

export class PcmFifo {
    constructor(capacity, recycle) {
        this.slots = new Array(capacity);
        this.recycle = recycle;
        this.capacity = capacity;
        this.head = 0;
        this.count = 0;
        this.offset = 0;
    }

    get frames() { return this.count * BLOCK - this.offset; }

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
