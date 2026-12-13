const assert = require('assert');

// Mock window environment for headless Node.js test
global.window = {};

// Load patch data
const patchData = require('../tools/amy-studio/js/patch-data.js');
global.AMY_FACTORY_PATCHES = patchData.AMY_FACTORY_PATCHES;
global.DEFAULT_PATCH_TEMPLATE = patchData.DEFAULT_PATCH_TEMPLATE;

// Mock AMY audio bridge & hardware sync to capture wire commands
const sentWires = [];
const sentSerialCmds = [];

global.window.amyAudioBridge = {
  isPlaying: true,
  sendWire: wire => sentWires.push(wire)
};
global.window.esp32HardwareSync = {
  isConnected:true,
  sendSerialCommand: cmd => sentSerialCmds.push(cmd),
  sendWireIfConnected: wire => sentSerialCmds.push(wire)
};

// Load SynthStateManager
const synthStateMod = require('../tools/amy-studio/js/synth-state.js');
const SynthStateManager = synthStateMod.SynthStateManager || global.window.synthStateManager.constructor;
const mgr = new SynthStateManager();

console.log("=== RUNNING AMY STUDIO LOCAL COMMAND TESTS ===");

// 1. Check patch database count
console.log("Test 1: Patch count parity (256 factory + 5 extra kits)...");
assert.strictEqual(global.AMY_FACTORY_PATCHES.length, 261);
assert.strictEqual(global.AMY_FACTORY_PATCHES[0].name.includes("Brass Set 1"), true);
assert.strictEqual(global.AMY_FACTORY_PATCHES[128].name.includes("BRASS 1"), true);
assert.strictEqual(global.AMY_FACTORY_PATCHES[255].name.includes("EXPLOSION"), true);
console.log("  PASS: catalog entries found.");

// 2. Test Preset Loading routes to Synth 1 (i1iv8K...)
console.log("Test 2: Preset loading targeting Synth 1 (i1)...");
sentWires.length = 0;
sentSerialCmds.length = 0;
mgr.loadFactoryPatch(0); // Juno Brass Set 1
assert.strictEqual(sentWires.some(w => w.startsWith("i1iv10K0Z") || w.startsWith("i1iv8K0Z")), true);
assert.deepStrictEqual(sentSerialCmds, []);
mgr.setParam('filter_cutoff', 3500);
mgr.setParam('filter_res', 4.5);
assert.deepStrictEqual(sentWires.slice(1), ['i1v0F3500Z','i1v0R4.5Z']);

// DX7 operators have no validated mapping. Refuse absolute oscillator edits.
sentWires.length = 0;
mgr.loadFactoryPatch(128);
assert.strictEqual(sentWires[0], 'i1iv8K128Z');
for (const key of ['fm_op1_ratio','fm_op1_amp','wave_type']) {
  assert.throws(() => mgr.setParam(key,2), /indisponível/);
}
mgr.loadCustom();
mgr.setParam('wave_type',2);
assert.strictEqual(sentWires.at(-1),'i1v0w2Z');
assert.deepStrictEqual(sentSerialCmds, []);

// Exercise the actual legacy guard, even when a caller sets isConnected.
require('../tools/amy-studio/js/hardware-sync');
const sync = window.esp32HardwareSync;
sync.isConnected = true;
sync.serialWriter = {write: data => sentSerialCmds.push(data)};
for (const channel of [0,1,9]) {
  assert.strictEqual(sync.noteOn(channel,60,0.8),false);
  assert.strictEqual(sync.noteOff(channel,60),false);
}
assert.deepStrictEqual(sentSerialCmds, []);
console.log('PASS: local commands and disabled hardware writes');
