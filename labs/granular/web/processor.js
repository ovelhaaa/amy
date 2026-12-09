class GranularProcessor extends AudioWorkletProcessor {
  constructor({processorOptions: {module, pool, emitters}}) {
    super();
    const imports = {wasi_snapshot_preview1: {proc_exit: () => { throw Error("WASM terminated"); }}};
    this.wasm = new WebAssembly.Instance(module, imports).exports;
    this.wasm._initialize?.();
    if (!this.wasm.initialize(sampleRate, pool, emitters)) throw Error("Perfil granular inválido");
    this.audio = new Float32Array(this.wasm.memory.buffer, this.wasm.render(0), 2048);
    this.report = new Float64Array(this.wasm.memory.buffer, this.wasm.inspect(), this.wasm.snapshot_capacity());
    this.upload = null;
    this.recording = null;
    this.written = 0;
    this.peak = 0;
    this.lastFired = 0;
    this.lastFrames = 0;
    this.quantum = 0;
    this.port.onmessage = ({data}) => this.command(data);
    this.port.postMessage({type: "ready"});
  }

  command(message) {
    const w = this.wasm;
    switch (message.type) {
      case "begin": {
        const {frames, channels, rate, root, id} = message;
        if (!Number.isInteger(frames) || frames < 1 || frames > 2_880_000 ||
            ![1, 2].includes(channels) || !Number.isInteger(rate) || rate < 8000 || rate > 96000 ||
            !Number.isInteger(root) || root < 0 || root > 127) {
          this.upload = null;
          this.port.postMessage({type: "sample", id, ok: false});
          break;
        }
        this.upload = {...message, offset: 0,
          pcm: new Int16Array(w.memory.buffer, w.input_buffer(), frames * channels)};
        break;
      }
      case "chunk": {
        const u = this.upload;
        if (!u || u.id !== message.id) break;
        if (message.offset !== u.offset || !(message.pcm instanceof Int16Array) ||
            !message.pcm.length || message.pcm.length > 8192 || u.offset + message.pcm.length > u.pcm.length) {
          this.upload = null;
          this.port.postMessage({type: "sample", id: u.id, ok: false});
          break;
        }
        u.pcm.set(message.pcm, u.offset);
        u.offset += message.pcm.length;
        this.port.postMessage({type: "chunk", id: u.id, offset: u.offset});
        break;
      }
      case "commit": {
        const u = this.upload;
        if (!u || u.id !== message.id) break;
        this.upload = null;
        const ok = u.offset === u.pcm.length && Boolean(w.commit_sample(u.frames, u.rate, u.channels, u.root));
        this.port.postMessage({type: "sample", id: u.id, ok});
        break;
      }
      case "region": w.region(message.begin, message.end); break;
      case "params": for (const [id, value] of message.values) w.param(id, value); break;
      case "seed": w.seed(message.value); break;
      case "note": {
        const accepted = w.note(message.id, message.channel, message.pitch, message.velocity,
                                message.bend, message.source);
        this.port.postMessage({type: "note", id: message.id, accepted});
        break;
      }
      case "off": w.off(message.id, Number(message.hold)); break;
      case "bend_channel": w.bend_channel(message.channel, message.value, message.source); break;
      case "bend": w.bend(message.id, message.value); break;
      case "sustain": w.sustain(message.channel, Number(message.down)); break;
      case "panic": w.panic(); break;
      case "record":
        if (this.recording) break;
        this.recording = message.buffer;
        this.written = 0;
        break;
      case "finish":
        if (this.recording) {
          this.port.postMessage({type: "take", pcm: this.recording, count: this.written},
                                [this.recording.buffer]);
          this.recording = null;
        }
        break;
      case "stats": {
        w.inspect();
        const voice_at = 16 + this.report[7] * 7;
        const stride = w.voice_stride(), diagnostics_at = voice_at + stride * this.report[9];
        const stats = this.report.slice(0, voice_at);
        const voices = Array.from({length: this.report[9]}, (_, i) =>
          Array.from(this.report.subarray(voice_at + i * stride, voice_at + (i + 1) * stride)));
        const diagnostics = Array.from(this.report.subarray(diagnostics_at, diagnostics_at + w.diagnostics_size()));
        const frames = stats[0] - this.lastFrames;
        const fired = stats[1] - this.lastFired;
        this.port.postMessage({type: "stats", stats, voices, diagnostics, quantum: this.quantum, peak: this.peak,
          rate: frames > 0 ? fired * sampleRate / frames : 0,
          full: Boolean(this.recording && this.written === this.recording.length)}, [stats.buffer]);
        this.peak = 0;
        this.lastFrames = stats[0];
        this.lastFired = stats[1];
        break;
      }
    }
  }

  process(_inputs, outputs) {
    const left = outputs[0][0], right = outputs[0][1];
    this.quantum = left.length;
    let offset = 0;
    while (offset < left.length) {
      const count = Math.min(1024, left.length - offset);
      this.wasm.render(count);
      for (let i = 0; i < count; ++i) {
        const l = this.audio[2 * i], r = this.audio[2 * i + 1];
        left[offset + i] = l;
        right[offset + i] = r;
        this.peak = Math.max(this.peak, Math.abs(l), Math.abs(r));
        if (this.recording && this.written < this.recording.length) {
          this.recording[this.written++] = l;
          this.recording[this.written++] = r;
        }
      }
      offset += count;
    }
    return true;
  }
}
registerProcessor("p4my-granular", GranularProcessor);
