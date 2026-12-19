export const profileKeys = ["sampleRateHz", "blockFrames", "channels", "voices",
    "oscillatorsPerVoice", "patchCount", "romCompatibility", "parameterCount", "v2RecordBytes", "romFactoryCount"];
// Legacy ABI readback triple preserved strictly for state.effective compatibility.
const legacyEffectiveIds = [0, 5, 11];
const stateKeys = ["patch", "family", "patchState", "active", "sustain", "editRevision",
    "fxRevision", "clipped", "oom", "generation", "patchRevision"];
const eventKind = {on: 0, off: 1, sustain: 2, bend: 3, panic: 4, allOff: 5, soundOff: 6, mod: 7};
export const ABI = 1;
export const PARAMETER_CONTRACT_VERSION = 1;

export class Runtime {
    constructor(module) {
        let memory;
        const wasi = {
            clock_time_get(clock, _precision, out) {
                const ms = clock === 0 ? Date.now() : performance.timeOrigin + performance.now();
                memory.setBigUint64(out, BigInt(Math.round(ms * 1000)) * 1000n, true);
                return 0;
            },
            fd_close: () => 8,
            fd_seek: () => 70,
            fd_write(fd, iov, count, result) {
                if (fd !== 1 && fd !== 2) return 8;
                let bytes = 0;
                for (let i = 0; i < count; i++) bytes += memory.getUint32(iov + 8 * i + 4, true);
                memory.setUint32(result, bytes, true);
                return 0;
            }
        };
        // Optional upstream JS MIDI/transfer hooks are absent in this host.
        const {exports: w} = new WebAssembly.Instance(module, {
            wasi_snapshot_preview1: wasi, env: {emscripten_asm_const_int: () => 0}
        });
        memory = new DataView(w.memory.buffer);
        w._initialize();
        this.w = w;
        this.memory = memory;
        this.parameterIds = Array.from({length: w.p4my_parameter_count()}, (_, i) => w.p4my_parameter_id(i));
        this.parameterIndex = new Map(this.parameterIds.map((id, i) => [id, i]));
        this.address = w.p4my_workspace();
        this.profile = Object.fromEntries(profileKeys.map((key, i) => [key, w.p4my_profile(i)]));
        this.pcm = new Int16Array(w.memory.buffer, this.address, this.profile.blockFrames * 2);
        this.values = new Float32Array(w.memory.buffer, this.address, 3);
        this.bytes = new Uint8Array(w.memory.buffer);
        this.decoder = new TextDecoder();
    }

    readString(address) {
        return this.decoder.decode(this.bytes.subarray(address, this.bytes.indexOf(0, address)));
    }

    manifest() {
        const {w, profile} = this;
        this.check(w.p4my_build_info(this.address, 4096), "manifest");
        const build = JSON.parse(this.readString(this.address));
        build.linkOptions = this.readString(w.p4my_browser_options());
        const patchParameterIds = this.parameterIds.filter(id => id < profile.parameterCount);
        const patches = Array.from({length: profile.patchCount}, (_, index) => {
            const id = w.p4my_patch_id(index);
            return {id, name: this.readString(w.p4my_patch_name(id)), family: w.p4my_patch_family(id),
                parameters: patchParameterIds.filter(p => w.p4my_patch_editable(id, p) === 1)};
        });
        const descriptors = this.parameterIds.map(id => {
            this.check(w.p4my_parameter_descriptor(id, this.address, 4096), "descriptor");
            return JSON.parse(this.readString(this.address));
        });
        const patchParameterCount = descriptors.filter(d => d.scope === "patch").length;
        const sessionParameterCount = descriptors.filter(d => d.scope === "session").length;
        if (patchParameterCount !== profile.parameterCount ||
            patchParameterCount + sessionParameterCount !== descriptors.length) {
            throw new Error("Inconsistent parameter contract counts");
        }
        const parameterContract = {
            version: w.p4my_parameter_version(),
            totalCount: descriptors.length,
            patchParameterCount,
            sessionParameterCount,
            descriptors
        };
        return {...build, parameterContract, abi: ABI, profile, patches, memoryBytes: this.bytes.length,
            musicalProfile: "guition-editor-8", controls: [...Object.keys(eventKind),
                "load", "edit", "clear", "clearAll", "echo", "saveV2", "restoreV2", "state"]};
    }

    check(status, action) {
        if (status !== 0) throw new Error(`P4my ${action} (${status})`);
    }

    begin() { this.check(this.w.p4my_begin(), "begin"); }
    end() { this.check(this.w.p4my_end(), "end"); }

    command({type, args}) {
        const w = this.w;
        switch (type) {
            case "load": return w.p4my_load(args[0]);
            case "edit": return w.p4my_override(args[0], args[1]);
            case "clearAll": return w.p4my_clear_overrides();
            case "clear": return w.p4my_clear_override(args[0]);
            case "echo": return w.p4my_echo(args[0], args[1], args[2]);
            case "state": return 0;
            default:
                return Object.hasOwn(eventKind, type) ?
                    w.p4my_event(eventKind[type], args[0] ?? 0, args[1] ?? 0, args[2] ?? 0) : 2;
        }
    }

    state() {
        const w = this.w;
        const state = Object.fromEntries(stateKeys.map((key, i) => [key, w.p4my_state(i)]));
        state.effective = legacyEffectiveIds.map(p =>
            w.p4my_effective(p, this.address) === 0 ? this.values[0] : null);
        state.echo = w.p4my_echo_state(this.address, 3) === 0 ? Array.from(this.values) : null;
        return state;
    }

    readParameterAt(id) {
        const {address, memory, w} = this;
        const status = w.p4my_parameter_state(id, address);
        if (status === 3) return null;
        this.check(status, "parameter state");
        return {
            original: memory.getFloat32(address, true), applied: memory.getFloat32(address + 4, true),
            manual: memory.getFloat32(address + 8, true), overridden: Boolean(memory.getUint32(address + 12, true)),
            options: memory.getUint32(address + 16, true)
        };
    }

    parameterState() {
        return this.parameterIds.map(id => this.readParameterAt(id));
    }

    parameterStateFor(ids) {
        const entries = [];
        const seen = new Set();
        for (const id of ids) {
            if (seen.has(id)) continue;
            const index = this.parameterIndex.get(id);
            if (index === undefined) continue;
            seen.add(id);
            entries.push([index, this.readParameterAt(id)]);
        }
        return entries;
    }

    saveOverridesV2() {
        const size = this.profile.v2RecordBytes;
        const status = this.w.p4my_save_overrides_v2(this.address, size);
        if (status !== 0) return {status, bytes: null};
        return {status: 0, bytes: this.bytes.slice(this.address, this.address + size)};
    }

    restoreOverridesV2(record) {
        const size = this.profile.v2RecordBytes;
        if (!(record instanceof Uint8Array) || record.byteLength !== size) return 2;
        this.bytes.set(record, this.address);
        return this.w.p4my_restore_overrides_v2(this.address, size);
    }

    render() {
        this.check(this.w.p4my_render(this.address, this.pcm.length), "render");
        return this.pcm;
    }
}
