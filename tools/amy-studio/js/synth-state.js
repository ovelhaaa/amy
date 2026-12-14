// Local AMY profile. Values on the wire use Hz, milliseconds, dB and linear gains.
// A group is one atomic AMY parameter (notably the entire breakpoint list).
const rom = typeof module === 'undefined' ? JUNO_ROM : require('./juno-rom');
const junoKeys = ['filter_cutoff','filter_res','amp_attack','amp_decay','amp_sustain','amp_release',
  'eq_low','eq_mid','eq_high','chorus_level','chorus_rate','chorus_depth'];
const nativeBus = {
  reverb_level:0, reverb_size:0.85, reverb_damp:0.5,
  delay_level:0, delay_time:500, delay_feedback:0,
  chorus_level:0, chorus_rate:0.5, chorus_depth:0.5,
  eq_low:0, eq_mid:0, eq_high:0
};
const controls = {
  wave_type:[0,5,'int'], duty:[0.05,0.95], feedback:[0,1],
  filter_type:[0,8,'int'], filter_cutoff:[20,12000], filter_res:[0.5,16],
  amp_attack:[0,3000], amp_decay:[0,5000], amp_sustain:[0,1], amp_release:[0,6000],
  eg0_type:[0,3,'int'],
  reverb_level:[0,1], reverb_size:[0.1,1], reverb_damp:[0,1],
  chorus_level:[0,1], chorus_rate:[0.1,8], chorus_depth:[0,1],
  delay_level:[0,1], delay_time:[10,740], delay_feedback:[0,0.9],
  eq_low:[-15,15], eq_mid:[-15,15], eq_high:[-15,15], masterVolume:[0,2]
};
const routes = [
  ['filter_cutoff',100,11900], ['filter_res',0.5,11.5], ['chorus_level',0,0.5],
  ['duty',0.1,0.8], ['amp_attack',2,998], ['amp_release',10,2990],
  ['reverb_level',0,0.75], ['feedback',0,0.25]
];
const groups = [
  ['i1v0w','wave_type'], ['i1v0d','duty'], ['i1v0b','feedback'],
  ['i1v0G','filter_type'], ['i1v0F','filter_cutoff'], ['i1v0R','filter_res'],
  ['i1v0T','eg0_type'], ['i1v0A','amp_attack',1,'amp_decay','amp_sustain','amp_release',0],
  ['h','reverb_level','reverb_size','reverb_damp'],
  ['k','chorus_level',320,'chorus_rate','chorus_depth'],
  ['M','delay_level','delay_time',743,'delay_feedback'],
  ['x','eq_low','eq_mid','eq_high'], ['V','masterVolume']
];
function check(ok, message) {
  if (!ok) throw new Error(message);
}
function record(value, allowed) {
  check(value && Object.getPrototypeOf(value) === Object.prototype, 'Objeto inválido');
  for (const key of Object.keys(value)) check(allowed.includes(key), 'Campo não suportado: '+key);
}
function number(key,value,[min,max,kind]) {
  check(Number.isFinite(value) && value >= min && value <= max &&
    (!kind || Number.isInteger(value)), 'Valor inválido: '+key);
}
function available(p,key) {
  if (!Object.hasOwn(controls,key)) return false;
  if (p.origin === 'custom' || Object.hasOwn(nativeBus,key) || key === 'masterVolume') return true;
  return p.id < 128 && (junoKeys.includes(key) || key === 'filter_type' || key === 'eg0_type');
}
function initial(id = null) {
  const factory = id !== null;
  const entry = factory ? AMY_FACTORY_PATCHES[id] : DEFAULT_PATCH_TEMPLATE;
  check(!factory || (Number.isInteger(id) && id >= 0 && id < 256 && entry.id === id &&
    entry.basePatch === id), 'Factory indisponível');
  return {format:'amy-studio',version:1,origin:factory?'factory':'custom',id,
    name:entry.name,overrides:{},macros:structuredClone(DEFAULT_PATCH_TEMPLATE.macros)};
}
function validate(p) {
  if (p && Object.hasOwn(p,'wireCommand')) throw new Error('wire legado não traduzível com segurança');
  record(p,Object.keys(initial()));
  check(p.format === 'amy-studio' && p.version === 1,'Formato ou versão incompatível');
  check(Object.hasOwn(p,'id') && initial(p.id).origin === p.origin,'Origem inválida');
  check(typeof p.name === 'string' && p.name.trim() && p.name.length <= 80 &&
    !/[\x00-\x1f\x7f<>]/.test(p.name),'Nome inválido');
  record(p.overrides,Object.keys(controls));
  for (const [key,value] of Object.entries(p.overrides)) {
    check(available(p,key),'Controle indisponível: '+key);
    number(key,value,controls[key]);
  }
  check(Array.isArray(p.macros) && p.macros.length === 8,'Macros inválidas');
  for (const [i,m] of p.macros.entries()) {
    record(m,['name','val']);
    check(m.name === DEFAULT_PATCH_TEMPLATE.macros[i].name,'Macro inválida');
    number(m.name,m.val,[0,100]);
  }
  return structuredClone(p);
}

// Old flat files have no override mask. Only accept an unambiguous base and
// changes distinguishable from the old catalogue. Never run imported wire.
function decodePatch(input) {
  if (input?.format !== undefined || input?.wireCommand !== undefined) return validate(input);
  const factory = input?.basePatch !== undefined;
  if (factory) check(Number.isInteger(input.basePatch),'basePatch inválido');
  check(factory || input?.origin === 'custom','Legado ambíguo: informe a origem custom ou basePatch');
  const p = initial(factory ? input.basePatch : null);
  const defaults = {...DEFAULT_PATCH_TEMPLATE,engine_patch:0,
    ...(factory ? AMY_FACTORY_PATCHES[p.id] : {origin:'custom'})};
  record(input,Object.keys(defaults));
  p.name = input.name;
  if (Object.hasOwn(input,'macros')) p.macros = input.macros;
  for (const [key,value] of Object.entries(input)) {
    if (key === 'name' || key === 'macros' || defaults[key] === value) continue;
    check(available(p,key),'Legado incompatível: '+key);
    p.overrides[key] = value;
  }
  return validate(p);
}
function effective(p) {
  const juno = p.origin === 'factory' && p.id < 128;
  const base = p.origin === 'custom' ? DEFAULT_PATCH_TEMPLATE : {
    ...nativeBus,voice_count:AMY_FACTORY_PATCHES[p.id].voice_count,
    ...(juno ? {filter_type:4,eg0_type:0,...Object.fromEntries(junoKeys.map((k,i)=>[k,rom[p.id][i]]))} : {})
  };
  return {...base,masterVolume:1,...p,...p.overrides};
}
function wire(group,values) {
  const [prefix,...fields] = group;
  const args = fields.map(f => {
    if (typeof f === 'number') return f;
    const value = values[f];
    return /^amp_(attack|decay|release)$/.test(f) ? Math.round(value) : value.toFixed(6).replace(/\.?0+$/, '');
  });
  return prefix+args.join(',')+'Z';
}
function commands(p,previous,changed,resetBus) {
  const values = effective(p);
  const factory = p.origin === 'factory';
  const result = [];
  if (!changed) result.push('i1iv'+values.voice_count+(factory?'K'+p.id:'in1')+'Z');
  for (const group of groups) {
    if (changed && !group.includes(changed)) continue;
    const active = group.some(k => Object.hasOwn(p.overrides,k));
    // Global buses outlive an instrument. Undo the previous edits only when
    // K does not itself restore that group (Juno embeds x and k).
    const bus = !group[0].startsWith('i');
    const embedded = factory && p.id < 128 && ['x','k'].includes(group[0]);
    const reset = bus && !embedded && (resetBus || (previous && wire(group,previous) !== wire(group,values)));
    if (active || reset || (!factory && group[0] !== 'V')) result.push(wire(group,values));
  }
  return result;
}

class SynthStateManager {
  constructor() {
    this.snapshot = initial();
    this.undoStack = [];
    this.redoStack = [];
    this.listeners = [];
    this.desiredRevision = 0;
    this.appliedRevision = null; // accepted by send_wire, no DSP read-back
    this.applied = null;
    this.error = null;
    this.isDirty = false;
  }
  get currentPatch() { return effective(structuredClone(this.snapshot)); }
  get pending() { return this.desiredRevision !== this.appliedRevision; }
  exportPatch() { return validate(this.snapshot); }
  supports(key) {
    const macro = /^macro_([0-7])$/.exec(key);
    return available(this.snapshot,macro ? routes[macro[1]][0] : key);
  }
  subscribe(fn) { this.listeners.push(fn); }
  notify(source) {
    for (const fn of this.listeners) fn(this.currentPatch,'all',source);
  }
  beginGesture() { this.gesture = 'start'; }
  endGesture() { this.gesture = null; }

  dispatch(next,changed) {
    const bridge = window.amyAudioBridge;
    if (!bridge?.isPlaying) return false;
    try {
      for (const msg of commands(next,this.applied,changed,this.resetBus)) {
        check(bridge.sendWire(msg) !== false,'Falha de envio AMY');
      }
      this.resetBus = false;
      this.applied = effective(next);
      this.error = null;
      return true;
    } catch (err) {
      this.error = err.message;
      this.appliedRevision = null;
      // A partial send can have changed any global bus. Force a full replay.
      this.resetBus = true;
      this.notify('error');
      throw err;
    }
  }
  applyFullPatch() {
    const sent = this.dispatch(this.snapshot);
    this.appliedRevision = sent ? this.desiredRevision : null;
    this.notify('replay');
    return sent;
  }
  commit(candidate,source,changed) {
    const next = validate(candidate);
    let sent;
    try {
      sent = this.dispatch(next,this.pending ? null : changed);
    } catch (error) {
      // No transaction/ACK exists on the wire. Keep the old logical patch
      // and attempt one compensating restore after a partial import.
      if (source === 'import') {
        try {
          this.applyFullPatch();
          this.error = error.message;
        } catch (restoreError) {
          this.error = error.message + ' · restauração pendente: ' + restoreError.message;
        }
        this.notify('error');
      }
      throw error;
    }
    if (!changed) this.endGesture();
    if (source === 'undo') {
      this.undoStack.pop();
      this.redoStack.push(this.snapshot);
    } else {
      if (this.gesture !== 'moving') this.undoStack.push(this.snapshot);
      if (this.undoStack.length > 50) this.undoStack.shift();
      if (source === 'redo') this.redoStack.pop();
      else this.redoStack.length = 0;
    }
    if (this.gesture) this.gesture = 'moving';
    this.snapshot = next;
    this.desiredRevision++;
    if (sent) this.appliedRevision = this.desiredRevision;
    this.isDirty = true;
    this.notify(source);
  }
  undo() { if (this.undoStack.length) this.commit(this.undoStack.at(-1),'undo'); }
  redo() { if (this.redoStack.length) this.commit(this.redoStack.at(-1),'redo'); }
  setParam(key,value) {
    check(this.supports(key) && Object.hasOwn(controls,key),'Controle indisponível: '+key);
    const next = this.exportPatch();
    next.overrides[key] = value;
    this.commit(next,'user',key);
  }
  setMacro(i,value) {
    number('macro',i,[0,7,'int']);
    number('macro',value,[0,100]);
    const [key,offset,scale] = routes[i];
    const next = this.exportPatch();
    next.macros[i].val = value;
    next.overrides[key] = offset + scale * (value/100);
    this.commit(next,'macro',key);
  }
  loadFactoryPatch(id) {
    check(Number.isInteger(id),'ID inválido');
    this.commit(initial(id),'preset');
  }
  loadCustom() { this.commit(initial(),'custom'); }
  importPatch(input) { this.commit(decodePatch(input),'import'); }
}
window.synthStateManager = new SynthStateManager();
if (typeof module !== 'undefined') module.exports = {SynthStateManager,decodePatch,validate,controls,groups,available,routes};
