// Local profile only. Emit a machine-readable inventory and check the actual
// generated AMY keyword table, HTML bounds and snapshot paths in the same run.
const fs = require('node:fs');
const assert = require('node:assert/strict');
global.window = {};
Object.assign(global,require('../js/patch-data'));
require('../../../src/amy_api.generated');
const {controls,groups,routes,SynthStateManager} = require('../js/synth-state');
const html = fs.readFileSync(__dirname+'/../index.html','utf8');
const api = ['wave','duty','feedback','filter_type','filter_freq','resonance','eg0_type',
  'eg0','reverb','chorus','echo','eq','volume'];
for (const [i,[prefix]] of groups.entries()) {
  assert.equal(prefix.replace(/^i1v0/,''),AMY_KW_MAP[api[i]].wire);
}
assert.equal(amy_message({synth:1,num_voices:8,oscs_per_voice:1}),'i1iv8in1Z');
assert.equal(amy_message({reset:AMY.RESET_ALL_NOTES}),'S131072Z');
const elements = new Map(Array.from(html.matchAll(/<[^>]*data-param="([\w]+)"[^>]*>/g),
  ([tag,key])=>[key,tag]));
const profiles = {custom:new SynthStateManager(),juno:new SynthStateManager(),dx7:new SynthStateManager()};
profiles.juno.loadFactoryPatch(0);
profiles.dx7.loadFactoryPatch(128);
const ids = new Set([...elements.keys(),...Object.keys(controls)]);
const inventory = [];
for (const id of ids) {
  const macro = /^macro_(\d)$/.exec(id);
  const key = macro ? routes[macro[1]][0] : id;
  const group = groups.find(g=>g.includes(key));
  if (!group) {
    assert.match(id,/^(portamento_ms|filter_env_amt|eg1_type|fm_op[1-6]_(ratio|amp|fb))$/);
    inventory.push({id,available:false});
    continue;
  }
  const [min,max,kind] = macro ? [0,100] : controls[key];
  const tag = elements.get(id);
  if (!tag) assert.match(id,/^amp_/);
  else if (!tag.startsWith('<select')) {
    assert.equal(Number(tag.match(/min="([^"]+)"/)[1]),min,id);
    assert.equal(Number(tag.match(/max="([^"]+)"/)[1]),max,id);
  }
  const unit = macro ? '%' : kind ? 'enum' : /cutoff|rate/.test(id) ? 'Hz'
    : /^eq_/.test(id) ? 'dB' : /attack|decay|release|time/.test(id) ? 'ms' : 'linear';
  const families = Object.keys(profiles).filter(f=>profiles[f].supports(id));
  const defaults = Object.fromEntries(families.map(f=>[f,f==='juno' ? 'juno-rom.js / AMY bus'
    : macro ? 'patch-data.js' : profiles[f].currentPatch[key]]));
  inventory.push({id,unit,min,max,families,defaults,target:group[0],override:key,
    persistence:macro ? 'macros + overrides' : 'overrides',evidence:'AMY_KW_MAP, e1.test.js'});
  for (const f of families) {
    const state = profiles[f];
    for (const value of [min,max]) {
      if (macro) state.setMacro(Number(macro[1]),value);
      else state.setParam(key,value);
      const snapshot = state.exportPatch();
      state.importPatch(snapshot);
      assert.deepEqual(state.exportPatch(),snapshot);
    }
  }
}
if (!process.argv.includes('--check')) console.log(JSON.stringify(inventory,null,2));
