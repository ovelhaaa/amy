export const CAPACITY = 128;
export const BATCH = 16;

// Each command has a sequence, a transport generation, a type and numeric arguments.
const schema = {
    on: [[0, 15], [0, 127], [0, 127]], off: [[0, 15], [0, 127]],
    sustain: [[0, 15], [0, 0], [0, 1]], bend: [[0, 15], [0, 0], [-8192, 8191]],
    allOff: [[0, 15]], soundOff: [[0, 15]], mod: [[0, 15], [0, 0], [0, 127]],
    panic: [], load: [[0, 65535]], edit: [[0, 57], null], clear: [[0, 57]],
    echo: [null, null, null], state: []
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

function priority({type, args}) {
    if (type === "allOff" || type === "soundOff") return 4;
    if (type === "off" || (type === "on" && args[2] === 0)) return 3;
    if (type === "sustain" && args[2] === 0) return 2;
    if (type === "on" || type === "sustain") return 1;
    return 0;
}

export class CommandQueue {
    constructor(onDrop, onSafety) {
        this.pending = [];
        this.onDrop = onDrop;
        this.onSafety = onSafety;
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
                if (rank >= 2) this.onSafety();
                return false;
            }
            this.onDrop(this.pending.splice(victim, 1)[0], "Fila cheia");
        }
        this.pending.push(cmd);
        return true;
    }

    take() { return this.pending.splice(0, BATCH); }
}
