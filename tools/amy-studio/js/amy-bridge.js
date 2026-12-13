// docs/amy.js publishes amy_module only after amy_start_web(). The async
// live-start binding returns void; verify both WebAudio and the render clock.
class AmyAudioBridge {
  constructor(timeoutMs = 5000) {
    this.timeoutMs = timeoutMs;
    this.isReady = false;
    this.isPlaying = false;
    this.sampleRate = null;
    this.queue = [];
    this.error = null;
    this.analyserNode = null;
    this.waveformData = new Uint8Array(512);
    this.spectrumData = new Uint8Array(256);
  }
  get moduleAvailable() { return !!window.amy_c_api; }
  init() {
    const api = window.amy_c_api;
    this.isReady = !!(window.amy_module && typeof api?.send_wire === 'function' &&
      typeof api.process_single_midi_byte === 'function' && typeof api.ticks_ms === 'function');
    return this.isReady;
  }
  report(error = null) {
    this.error = error;
    this.onStatusChange?.({ready:this.isReady,playing:this.isPlaying,error});
  }
  startAudio() {
    if (this.starting) return this.starting;
    if (this.isPlaying) return Promise.resolve(true);
    if (window.navigator?.userActivation && !window.navigator.userActivation.isActive) {
      this.report('Clique para ativar o áudio');
      return Promise.resolve(false);
    }
    this.starting = this.unlock().catch(err => {
      this.isPlaying = false;
      const discarded = this.queue.length;
      this.queue.length = 0;
      this.report(err.message + (discarded ? ' · MIDI descartado: '+discarded : ''));
      return false;
    }).finally(() => { this.starting = null; });
    this.report();
    return this.starting;
  }
  async unlock() {
    const deadline = Date.now()+this.timeoutMs;
    const poll = async predicate => {
      while (!predicate()) {
        if (Date.now() >= deadline) throw new Error('Timeout AMY');
        await new Promise(resolve => setTimeout(resolve,10));
      }
    };
    await poll(()=>this.init());
    if (typeof window.amy_live_start_web !== 'function') throw new Error('Saída AMY indisponível');
    // Keep the underlying flight even on timeout. A late resolution must
    // neither create a second device nor release stale note-ons.
    if (!this.output) {
      this.output = Promise.resolve(window.amy_live_start_web()).catch(err => {
        this.output = null;
        throw err;
      });
    }
    const bounded = async operation => {
      let timer;
      try {
        return await Promise.race([operation,new Promise((_,reject) => {
          timer = setTimeout(()=>reject(new Error('Timeout de saída')),Math.max(0,deadline-Date.now()));
        })]);
      } finally { clearTimeout(timer); }
    };
    if (await bounded(this.output) === false) {
      this.output = null;
      throw new Error('Saída AMY recusada');
    }
    const device = () => window.miniaudio?.devices?.find(d=>d?.webaudio);
    await poll(device);
    const context = device().webaudio;
    if (context.state === 'suspended') await bounded(context.resume());
    const tick = window.amy_c_api.ticks_ms();
    await poll(()=>context?.state === 'running' && window.amy_c_api.ticks_ms() !== tick);
    this.sampleRate = context.sampleRate ?? null;
    context.onstatechange = () => {
      if (context.state !== 'running') {
        this.isPlaying = false;
        this.report('Saída suspensa');
      }
    };
    this.isPlaying = true;
    if (!window.synthStateManager.applyFullPatch()) throw new Error('Patch pendente');
    for (const bytes of this.queue.splice(0)) this.sendMidi(bytes);
    this.report(this.droppedMidi ? 'MIDI descartado: '+this.droppedMidi : null);
    return true;
  }
  sendWire(command) {
    if (!command || !this.isPlaying || !this.init()) {
      this.report('Comando recusado · AMY indisponível');
      return false;
    }
    if (window.amy_c_api.send_wire(command) === false) return false;
    this.onMidiLog?.({type:'WIRE',raw:command});
    return true;
  }
  sendMidi(bytes) {
    if (!this.isPlaying) {
      if (this.starting && this.queue.length < 256) {
        this.queue.push([...bytes]);
        return true;
      }
      const dropped = this.queue.length + 1;
      this.queue.length = 0;
      this.droppedMidi = (this.droppedMidi ?? 0) + dropped;
      this.report('MIDI recusado · ative o áudio ou reduza eventos');
      return false;
    }
    for (const b of bytes) window.amy_c_api.process_single_midi_byte(b,1);
    this.onMidiLog?.({type:'MIDI',data:bytes});
    return true;
  }
  noteOn(channel,note,velocity=1) {
    if (!velocity) return this.noteOff(channel,note);
    return this.sendMidi([144 | (channel&15),note&127,Math.max(1,Math.min(127,Math.round(127*velocity)))]);
  }
  noteOff(channel,note) { return this.sendMidi([128 | (channel&15),note&127,0]); }
  pitchBend(channel,bend) {
    const value = Math.round(8192+8191*bend);
    return this.sendMidi([224 | (channel&15),value&127,(value>>7)&127]);
  }
  controlChange(channel,cc,value) {
    return this.sendMidi([176 | (channel&15),cc&127,Math.max(0,Math.min(127,Math.round(value)))]);
  }
  programChange() { this.report('Program Change indisponível'); return false; }
  panic() {
    this.queue.length = 0;
    if (!this.isPlaying) return;
    this.sendWire('S131072Z');
    for (let ch=0; ch<16; ch++) {
      for (const cc of [64,123,120]) {
        for (const b of [176 | ch,cc,0]) window.amy_c_api.process_single_midi_byte(b,1);
      }
    }
  }
  getMetrics() {
    return {renderLoad:this.isPlaying ? window.amy_c_api.render_load?.() ?? null : null,
      isPlaying:this.isPlaying,sampleRate:this.sampleRate};
  }
  getWaveformData() {
    if (!this.analyserNode || !this.isPlaying) return null;
    this.analyserNode.getByteTimeDomainData(this.waveformData);
    return this.waveformData;
  }
  getSpectrumData() {
    if (!this.analyserNode || !this.isPlaying) return null;
    this.analyserNode.getByteFrequencyData(this.spectrumData);
    return this.spectrumData;
  }
}
window.amyAudioBridge = new AmyAudioBridge();
