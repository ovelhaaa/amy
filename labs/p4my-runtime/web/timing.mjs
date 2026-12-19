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

// Zero-allocation fixed-bucket distribution tracker for mean/P95/P99/min/max.
export class TimingStats {
    constructor(bucketMs = 0.02, bucketCount = 1000) {
        this.bucketMs = bucketMs;
        this.bucketCount = bucketCount;
        this.buckets = new Uint32Array(bucketCount + 1);
        this.reset();
    }

    reset() {
        this.buckets.fill(0);
        this.count = 0;
        this.sum = 0;
        this.min = Infinity;
        this.max = 0;
    }

    add(value) {
        if (!Number.isFinite(value) || value < 0) return;
        this.count++;
        this.sum += value;
        if (value < this.min) this.min = value;
        if (value > this.max) this.max = value;
        const idx = Math.floor(value / this.bucketMs);
        this.buckets[idx >= this.bucketCount ? this.bucketCount : idx]++;
    }

    percentile(fraction) {
        if (!this.count) return 0;
        const target = Math.ceil(this.count * fraction);
        let accumulated = 0;
        for (let i = 0; i < this.buckets.length; i++) {
            accumulated += this.buckets[i];
            if (accumulated >= target) {
                return i === this.bucketCount ? this.max : Math.min(this.max, (i + 1) * this.bucketMs);
            }
        }
        return this.max;
    }

    snapshot(target = null) {
        if (!this.count) return null;
        const out = target ?? {};
        out.count = this.count;
        out.mean = this.sum / this.count;
        out.p95 = this.percentile(0.95);
        out.p99 = this.percentile(0.99);
        out.min = this.min;
        out.max = this.max;
        return out;
    }
}

export function audioClock(context) {
    const before = absoluteNow();
    const frameMs = context.currentTime * 1000;
    return (before + absoluteNow()) / 2 - frameMs;
}
