export const qwerty = "awsedftgyhujkolp";
export const localChannel = 15;

export class Performance {
    constructor(send, onLost = () => {}) {
        this.send = send;
        this.onLost = onLost;
        this.notes = new Map();
        this.sustain = new Map();
    }

    on(owner, channel, note, velocity) {
        if (this.notes.has(owner) || !velocity) return false;
        let entry = [...this.notes.values()].find(held => held.channel === channel && held.note === note);
        if (!entry) {
            const seq = this.send("on", channel, note, velocity);
            if (!seq) return false;
            entry = {channel, note, seq};
        }
        this.notes.set(owner, entry);
        return true;
    }

    off(owner) {
        const entry = this.notes.get(owner);
        if (!entry) return;
        this.notes.delete(owner);
        if (![...this.notes.values()].includes(entry)) this.send("off", entry.channel, entry.note);
    }

    pedal(owner, channel, pressed) {
        if (!pressed) {
            const entry = this.sustain.get(owner);
            if (!entry) return false;
            this.sustain.delete(owner);
            if (![...this.sustain.values()].includes(entry)) this.send("sustain", entry.channel, 0, 0);
            return true;
        }
        let entry = [...this.sustain.values()].find(held => held.channel === channel);
        if (!entry) {
            const seq = this.send("sustain", channel, 0, 1);
            if (!seq) return false;
            entry = {channel, seq};
        }
        this.sustain.set(owner, entry);
        return true;
    }

    result({seq, status}) {
        // Sequences are unique across Engine generations. After reset there are
        // no owners for old sequences, even if a late ACK repeats a result.
        for (const owners of [this.notes, this.sustain]) {
            for (const [owner, entry] of owners) {
                if (entry.seq !== seq) continue;
                if (status) {
                    owners.delete(owner);
                    this.onLost(owner);
                }
            }
            if (!status) {
                const entry = [...owners.values()].find(held => held.seq === seq);
                if (entry) entry.seq = null;
            }
        }
    }

    channelOff(channel, hard, matches = () => true) {
        const notes = [...this.notes].filter(([, entry]) => entry.channel === channel);
        const pedals = [...this.sustain].filter(([, entry]) => entry.channel === channel);
        if ([...notes, ...pedals].some(([owner]) => !matches(owner))) {
            // Channel-wide commands would also release keys owned by another source.
            for (const [owner] of notes) if (matches(owner)) this.off(owner);
            for (const [owner] of pedals) if (matches(owner)) this.pedal(owner, channel, false);
            return;
        }
        for (const [owner] of notes) this.notes.delete(owner);
        for (const [owner] of pedals) this.sustain.delete(owner);
        this.send(hard ? "soundOff" : "allOff", channel);
    }

    reset() { this.notes.clear(); this.sustain.clear(); }
}

export function midi(data) {
    if (data.length !== 3 || data[1] > 127 || data[2] > 127) return;
    const [status, id, value] = data;
    const channel = status & 15;
    switch (status & 240) {
        case 0x80: return {type: "off", channel, id, value};
        case 0x90: return {type: value ? "on" : "off", channel, id, value};
        case 0xe0: return {type: "bend", channel, value: value * 128 + id - 8192};
        case 0xb0:
            if (id === 1) return {type: "mod", channel, value};
            if (id === 64) return {type: "sustain", channel, value: Number(value >= 64)};
            if (id === 120 || id === 123) return {type: "channelOff", channel, value: id === 120};
    }
}
