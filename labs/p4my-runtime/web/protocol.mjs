export const CAPACITY = 128;
export const BATCH = 16;
export const FM_ALGORITHM_PARAM_ID = 57;

// Each command has a sequence, a transport generation, a type and numeric arguments.
const schema = {
    on: [[0, 15], [0, 127], [0, 127]], off: [[0, 15], [0, 127]],
    sustain: [[0, 15], [0, 0], [0, 1]], bend: [[0, 15], [0, 0], [-8192, 8191]],
    allOff: [[0, 15]], soundOff: [[0, 15]], mod: [[0, 15], [0, 0], [0, 127]],
    panic: [], load: [[0, 65535]], edit: [[0, 0xffffffff], null], clear: [[0, 0xffffffff]], clearAll: [],
    echo: [null, null, null], saveV2: [], restoreV2: [], state: []
};
export function valid(command) {
    if (!command || !Object.hasOwn(schema, command.type) ||
        !Number.isSafeInteger(command.seq) || command.seq < 1 ||
        !Number.isSafeInteger(command.epoch) || command.epoch < 1 ||
        !Array.isArray(command.args)) return false;
    const limits = schema[command.type];
    return limits.length === command.args.length && limits.every((range, i) => {
        const value = command.args[i];
        return range ? Number.isInteger(value) && range[0] <= value && value <= range[1] : Number.isFinite(value);
    });
}

export function isRelease({type, args}) {
    return type === "panic" || type === "allOff" || type === "soundOff" ||
        type === "off" || (type === "on" && args[2] === 0) ||
        (type === "sustain" && args[2] === 0);
}

function priority(command) {
    if (isRelease(command)) return 2;
    return Number(command.type === "on" || command.type === "sustain");
}

export class CommandQueue {
    constructor(onDrop) {
        this.pending = [];
        this.onDrop = onDrop;
    }

    clear() {
        for (const cmd of this.pending.splice(0)) this.onDrop(cmd, "Geração invalidada");
    }

    push(cmd) {
        if (this.pending.length === CAPACITY) {
            const rank = priority(cmd);
            let victim = -1, victimRank = rank;
            for (let i = 0; i < this.pending.length; i++) {
                const candidate = priority(this.pending[i]);
                if (candidate < victimRank) {
                    victimRank = candidate;
                    victim = i;
                }
            }
            if (victim < 0) {
                this.onDrop(cmd, "Fila cheia");
                return false;
            }
            this.onDrop(this.pending.splice(victim, 1)[0], "Fila cheia");
        }
        this.pending.push(cmd);
        return true;
    }

    take() { return this.pending.splice(0, BATCH); }
}

// Coalesces continuous non-topology interactive control movements over a short
// window while always preserving final values on flush() and never delaying
// notes, releases, sustain, panic, patch switches, resets, topology, or V2 ops.
export function coalesceKey(type, args) {
    if (type === "edit" && args[0] !== FM_ALGORITHM_PARAM_ID) return `edit:${args[0]}`;
    if (type === "bend") return `bend:${args[0]}`;
    if (type === "mod") return `mod:${args[0]}`;
    if (type === "echo") return "echo";
    return null;
}

export class ControlCoalescer {
    constructor(send, {
        intervalMs = 16,
        schedule = fn => setTimeout(fn, intervalMs),
        cancel = id => clearTimeout(id),
        onCoalesced = () => {},
        onInvalidated = () => {}
    } = {}) {
        this.send = send;
        this.intervalMs = intervalMs;
        this.schedule = schedule;
        this.cancel = cancel;
        this.onCoalesced = onCoalesced;
        this.onInvalidated = onInvalidated;
        this.pending = new Map();
        this.timer = null;
        this.coalescedCount = 0;
    }

    hasPending() {
        return this.pending.size > 0;
    }

    cancelKey(key, reason = "Substituído") {
        if (!this.pending.has(key)) return false;
        const entry = this.pending.get(key);
        this.pending.delete(key);
        if (!this.pending.size && this.timer !== null) {
            this.cancel(this.timer);
            this.timer = null;
        }
        this.onInvalidated(key, entry, reason);
        return true;
    }

    enqueue(type, ...args) {
        const key = coalesceKey(type, args);
        if (!key) {
            // Generation-breaking commands invalidate queued continuous controls immediately.
            if (type === "panic" || type === "load") {
                this.clear("Geração invalidada");
                return this.send(type, ...args);
            }
            // Releases never wait behind a coalescer flush.
            if (isRelease({type, args})) {
                return this.send(type, ...args);
            }
            // Preserve causal order before Note On, Sustain On, discrete edits, topology, and V2 ops.
            if (this.pending.size) this.flush();
            return this.send(type, ...args);
        }
        if (this.pending.has(key)) {
            this.coalescedCount++;
            this.onCoalesced(key, this.pending.get(key));
        }
        this.pending.set(key, {type, args});
        if (this.timer === null) {
            this.timer = this.schedule(() => {
                this.timer = null;
                this.flush();
            });
        }
        return key;
    }

    flush() {
        if (this.timer !== null) {
            this.cancel(this.timer);
            this.timer = null;
        }
        if (!this.pending.size) return [];
        const entries = [...this.pending.values()];
        this.pending.clear();
        return entries.map(({type, args}) => this.send(type, ...args));
    }

    flushKeys(predicate) {
        if (!this.pending.size) return [];
        const matched = [];
        for (const [key, entry] of this.pending) {
            if (predicate(key, entry)) {
                matched.push(entry);
                this.pending.delete(key);
            }
        }
        if (!this.pending.size && this.timer !== null) {
            this.cancel(this.timer);
            this.timer = null;
        }
        return matched.map(({type, args}) => this.send(type, ...args));
    }

    clear(reason = "Geração invalidada") {
        if (this.timer !== null) {
            this.cancel(this.timer);
            this.timer = null;
        }
        if (!this.pending.size) return;
        const invalidated = [...this.pending.entries()];
        this.pending.clear();
        for (const [key, entry] of invalidated) {
            this.onInvalidated(key, entry, reason);
        }
    }
}
