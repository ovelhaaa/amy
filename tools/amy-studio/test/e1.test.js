const { test, beforeEach } = require('node:test');
const assert = require('node:assert/strict');
global.window = {};
Object.assign(global, require('../js/patch-data'));
require('../js/amy-bridge');
require('../js/hardware-sync');
const { SynthStateManager } = require('../js/synth-state');
const Bridge = window.amyAudioBridge.constructor;
const hw = window.esp32HardwareSync;
let state, wires, bridge;
beforeEach(() => {
  wires = [];
  state = window.synthStateManager = new SynthStateManager();
  window.amyAudioBridge = {isPlaying:true, sendWire: w => wires.push(w)};
  bridge = new Bridge(60);
  delete window.amy_module;
  delete window.amy_c_api;
  delete window.miniaudio;
  delete global.amy_live_start_web;
});

test('S01 factory only', () => {
  state.loadFactoryPatch(0);
  assert.deepEqual(wires, ['i1iv10K0Z']);
});
test('S02 sparse replay and history', () => {
  state.loadFactoryPatch(0);
  state.setParam('filter_cutoff', 550);
  state.setParam('amp_attack', 0);
  state.setParam('delay_feedback', 0);
  state.undo();
  wires.length = 0;
  state.redo();
  assert.deepEqual(wires, ['i1iv10K0Z','i1v0F550Z','i1v0A0,1,1355,0.354,232,0Z','M0,500,743,0Z']);
});
test('S03 custom, legacy wire fails closed', () => {
  state.applyFullPatch();
  assert.match(wires[0], /^i1iv8in1Z$/);
  assert.throws(() => state.importPatch({...DEFAULT_PATCH_TEMPLATE,engine_patch:0,wireCommand:'S32768Z'}), /wire/i);
});
test('S04 validate before mutation', () => {
  for (const v of [99, NaN, '2', null, Infinity, 1.5]) {
    assert.throws(() => state.setParam('wave_type',v));
  }
  assert.equal(state.undoStack.length,0);
  state.setParam('wave_type',0);
  state.setParam('reverb_damp',0);
  assert.match(wires.at(-1),/,0Z$/);
});
test('S05 gesture, macro and redo', () => {
  state.beginGesture();
  state.setMacro(6,50);
  state.setMacro(6,0);
  state.endGesture();
  assert.equal(state.undoStack.length,1);
  state.undo();
  assert.equal(state.currentPatch.macros[6].val,25);
  state.redo();
  assert.equal(state.currentPatch.reverb_level,0);
  state.undo();
  state.setParam('eq_mid',2);
  assert.equal(state.redoStack.length,0);
});
test('S06 canonical round trip', () => {
  state.loadFactoryPatch(0);
  state.setMacro(0,0);
  state.setParam('amp_sustain',0);
  state.setParam('chorus_depth',0);
  const patch = state.exportPatch();
  wires.length = 0;
  state.applyFullPatch();
  const expected = wires.splice(0);
  new SynthStateManager().importPatch(hw.unpackS3P(hw.packPatchToS3P(patch)));
  assert.deepEqual(wires,expected);
  state.importPatch(JSON.parse(JSON.stringify(patch)));
  assert.deepEqual(state.exportPatch(),patch);
});
test('S07 malformed input', () => {
  const bytes = hw.packPatchToS3P(state.exportPatch());
  bytes[3] = 2;
  assert.throws(() => hw.unpackS3P(bytes));
  const patch = state.exportPatch();
  for (const change of [{name:''},{version:2},{type:'scene'},{extra:1},{macros:[]},{overrides:{filter_cutoff:-1}}]) {
    assert.throws(() => state.importPatch({...patch,...change}));
  }
  assert.deepEqual(state.exportPatch(),patch);
  assert.equal(state.undoStack.length,0);
});
test('S08 single flight, replay before MIDI', async () => {
  let starts = 0;
  window.amyAudioBridge = bridge;
  window.amy_module = {};
  let clock = 0;
  window.amy_c_api = {ticks_ms:()=>++clock, send_wire:w=>wires.push(w), process_single_midi_byte:b=>wires.push(b)};
  window.amy_live_start_web = global.amy_live_start_web = async () => {
    starts++;
    window.miniaudio = {devices:[{webaudio:{state:'running',sampleRate:48000}}]};
  };
  state.loadFactoryPatch(0);
  const first = bridge.startAudio();
  bridge.noteOn(0,60);
  bridge.noteOff(0,60);
  await Promise.all([first,bridge.startAudio()]);
  assert.equal(starts,1);
  assert.deepEqual(wires,['i1iv10K0Z',144,60,127,128,60,0]);
  assert.equal(bridge.sampleRate,48000);
});
test('S09 unavailable', async () => {
  assert.equal(await bridge.startAudio(),false);
  assert.equal(bridge.getWaveformData(),null);
  assert.equal(bridge.getSpectrumData(),null);
  assert.equal(bridge.sampleRate,null);
});
test('S10 no legacy write even with connected port', async () => {
  hw.isConnected = true;
  const sent = [];
  hw.serialWriter = {write: data => sent.push(data)};
  assert.equal(await hw.uploadPatchToFlash(1,state.currentPatch),false);
  assert.deepEqual(sent,[]);
});

test('S08 rejection, timeout, retry and pending revision', async () => {
  window.amyAudioBridge = bridge;
  window.amy_module = {};
  let tick = 0;
  const context = {state:'running',sampleRate:44100};
  window.miniaudio = {devices:[{webaudio:context}]};
  window.amy_c_api = {ticks_ms:()=>tick,send_wire:w=>wires.push(w),process_single_midi_byte:b=>wires.push(b)};
  window.amy_live_start_web = async () => {throw Error('denied');};
  state.loadFactoryPatch(0);
  assert.equal(state.pending,true);
  assert.deepEqual(wires,[]);
  assert.equal(await bridge.startAudio(),false);
  assert.match(bridge.error,/denied/);
  let calls = 0;
  window.amy_live_start_web = async () => { calls++; };
  const timeout = bridge.startAudio();
  bridge.noteOn(0,60);
  assert.equal(await timeout,false);
  assert.equal(bridge.isPlaying,false);
  assert.match(bridge.error,/Timeout/);
  window.amy_c_api.ticks_ms = ()=>tick++;
  assert.equal(await bridge.startAudio(),true);
  assert.equal(calls,1);
  assert.equal(state.pending,false);
  assert.deepEqual(wires,['i1iv10K0Z']);
});
test('S07 rejection leaves patch and history intact and exposes partial dispatch', () => {
  state.loadFactoryPatch(0);
  const before = state.exportPatch();
  const history = structuredClone(state.undoStack);
  window.amyAudioBridge.sendWire = () => false;
  assert.throws(()=>state.importPatch({...before,overrides:{amp_decay:0}}));
  assert.equal(state.pending,true);
  assert.ok(state.error);
  assert.deepEqual(state.exportPatch(),before);
  assert.deepEqual(state.undoStack,history);
});
test('S03/S07 legacy validation and bounds', () => {
  const json = input => hw.decodeFile(new TextEncoder().encode(JSON.stringify(input)),false);
  const legacy = {...DEFAULT_PATCH_TEMPLATE,engine_patch:0,...AMY_FACTORY_PATCHES[0]};
  assert.deepEqual(json(legacy).overrides,{});
  assert.deepEqual(json({...legacy,amp_attack:0}).overrides,{amp_attack:0});
  for (const patch of [{...legacy,wireCommand:'i1K2Z'},{...legacy,version:2},
      {...legacy,transpose:5},{...legacy,filter_cutoff:1e8},{...legacy,name:2},
      {...legacy,basePatch:null},[],null,DEFAULT_PATCH_TEMPLATE]) assert.throws(()=>json(patch));
  for (const bytes of [[],[83,51,80],[83,51,80,1,255],[123],new Uint8Array(65537)]) {
    assert.throws(()=>hw.unpackS3P(new Uint8Array(bytes)));
  }
});
test('S01/S04 all enabled factory IDs round trip without template overrides', () => {
  for (let id=0; id<256; id++) {
    state.loadFactoryPatch(id);
    assert.deepEqual(hw.unpackS3P(hw.packPatchToS3P(state.exportPatch())),state.exportPatch());
    assert.equal(wires.shift(),'i1iv'+AMY_FACTORY_PATCHES[id].voice_count+'K'+id+'Z');
    wires.length = 0;
  }
});
test('S02 undo removes global FX left by previous patch', () => {
  state.loadFactoryPatch(0);
  state.setParam('reverb_level',0.7);
  state.undo();
  assert.equal(wires.at(-1),'h0,0.85,0.5Z');
});
test('S07 partial import compensates without committing new history', () => {
  state.loadFactoryPatch(0);
  const before = state.exportPatch();
  wires.length = 0;
  window.amyAudioBridge.sendWire = w => {
    wires.push(w);
    return wires.length !== 2;
  };
  assert.throws(()=>state.importPatch({...before,overrides:{amp_decay:0}}));
  assert.equal(wires[2],'i1iv10K0Z');
  assert.ok(state.error);
  assert.equal(state.pending,false);
  assert.deepEqual(state.exportPatch(),before);
  assert.equal(state.undoStack.length,1);
});
test('S08 pending startup times out, late completion never flushes stale notes', async () => {
  window.amyAudioBridge = bridge;
  window.amy_module = {};
  let finish;
  window.amy_c_api = {ticks_ms:()=>0,send_wire:w=>wires.push(w),process_single_midi_byte:b=>wires.push(b)};
  window.amy_live_start_web = () => new Promise(resolve=>{ finish = resolve; });
  const pending = bridge.startAudio();
  bridge.noteOn(0,60);
  assert.equal(await pending,false);
  finish();
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(bridge.isPlaying,false);
  assert.deepEqual(wires,[]);
  assert.match(bridge.error,/MIDI descartado/);
});
