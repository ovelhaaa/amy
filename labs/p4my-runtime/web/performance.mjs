export const qwerty = "awsedftgyhujkolp";
export const localChannel = 15;

export class Performance {
    constructor(send) {
        this.send = send;
        this.notes = new Map();
        this.sustain = new Map();
    }

    on(owner, channel, note, velocity) {
        if (this.notes.has(owner) || !velocity) return false;
        const alreadyHeld = [...this.notes.values()].some(entry => entry.channel === channel && entry.note === note);
        if (!alreadyHeld && !this.send("on", channel, note, velocity)) return false;
        this.notes.set(owner, {channel, note});
        return true;
    }

    off(owner) {
        const entry = this.notes.get(owner);
        if (!entry) return;
        this.notes.delete(owner);
        if (![...this.notes.values()].some(other => other.channel === entry.channel && other.note === entry.note))
            this.send("off", entry.channel, entry.note);
    }

    pedal(owner, channel, pressed) {
        const before = [...this.sustain.values()].includes(channel);
        if (pressed) this.sustain.set(owner, channel);
        else this.sustain.delete(owner);
        const after = [...this.sustain.values()].includes(channel);
        if (before !== after) this.send("sustain", channel, 0, Number(after));
    }

    channelOff(channel, hard) {
        for (const [owner, entry] of this.notes) if (entry.channel === channel) this.notes.delete(owner);
        for (const [owner, value] of this.sustain) if (value === channel) this.sustain.delete(owner);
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
