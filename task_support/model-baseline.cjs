const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const assert = require('node:assert/strict');
const cp = require('node:child_process');
const root = path.resolve(__dirname, '..');
cp.execFileSync(process.execPath, [path.join(__dirname, 'build.cjs')], {stdio:'inherit'});
fs.rmSync(path.join(root,'output/model-baseline.json'),{force:true});
// These import adapters do not implement browser events, focus or layout.
class ImportElement {}
ImportElement.prototype.matches = () => false;
const context = {navigator:{platform:'Linux',userAgent:'Node baseline'},Element:ImportElement,
  document:{createElement:()=>({querySelector(){return null;}})},console,setTimeout,clearTimeout,setImmediate,clearImmediate,Promise,crypto:globalThis.crypto};
vm.createContext(context);
vm.runInContext(fs.readFileSync(path.join(root,'dist/vendor.js'),'utf8'), context);
const registry = new context.Lumino.commands.CommandRegistry();
const state = {readonly:false,total:10};
let notifications=0;
registry.commandChanged.connect(()=>notifications++);
registry.addCommand('document:increment',{
  isEnabled:args=>!state.readonly&&args.delta>0,
  execute:args=>state.total+=args.delta
});
(async()=>{
  assert.equal(registry.isEnabled('document:increment',{delta:3}),true);
  assert.equal(await registry.execute('document:increment',{delta:3}),13);
  assert.equal(state.total,13);
  state.readonly=true;registry.notifyCommandChanged('document:increment');
  assert.equal(registry.isEnabled('document:increment',{delta:3}),false);
  state.readonly=false;registry.notifyCommandChanged('document:increment');
  assert.equal(registry.isEnabled('document:increment',{delta:0}),false);
  assert.equal(await registry.execute('document:increment',{delta:2}),15);
  assert.equal(notifications,3);
  registry.addKeyBinding({command:'document:increment',args:{delta:3},keys:['Ctrl U','Ctrl L'],selector:'.field'});
  assert.deepEqual(Array.from(registry.keyBindings[0].keys),['Ctrl U','Ctrl L']);
  fs.mkdirSync(path.join(root,'output'),{recursive:true});
  fs.writeFileSync(path.join(root,'output/model-baseline.json'),JSON.stringify({total:state.total,notifications,bindings:registry.keyBindings.length,assertions:8})+'\n');
  console.log('MODEL_BASELINE total=15 notifications=3 bindings=1 assertions=8');
})().catch(error=>{console.error(error);process.exitCode=1;});
