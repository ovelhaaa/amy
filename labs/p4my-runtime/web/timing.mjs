// Window and Worker use the shared monotonic time origin plus relative time.
// AudioWorklet uses the render frame clock, correlated by the Window.
export const absoluteNow = () => performance.timeOrigin + performance.now();

export class Samples {
    constructor() {
        this.count = 0;
        this.sum = 0;
        this.min = Infinity;
        this.max = 0;
    }

    add(value) {
        if (!Number.isFinite(value) || value < 0) return;
        this.count++;
        this.sum += value;
        this.min = Math.min(this.min, value);
        this.max = Math.max(this.max, value);
    }

    snapshot() {
        return this.count ? {count: this.count, mean: this.sum / this.count, min: this.min, max: this.max} : null;
    }
}

export function audioClock(context) {
    const before = absoluteNow();
    const frameMs = context.currentTime * 1000;
    return (before + absoluteNow()) / 2 - frameMs;
}
