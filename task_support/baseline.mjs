import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
const require=createRequire(import.meta.url);
const tern=require('../lib/tern');
require('../plugin/es_modules');
const defs=require('../defs/ecmascript.json');
function open(files){
 const s=new tern.Server({defs:[defs],plugins:{es_modules:{}},getFile:n=>files[n]||''});
 for(const [name,text] of Object.entries(files))s.addFile(name,text);
 return s;
}
function ask(s,query){return new Promise((resolve,reject)=>s.request({query},(err,r)=>err?reject(err):resolve(r)))}
const consumer='import label from "./source"; import {total} from "./named"; const observed=total; observed; label;';
const normal=open({'source.js':'export const count=3; export default "caption";','named.js':'export {count as total} from "./source";','consumer.js':consumer});
const total=await ask(normal,{type:'type',file:'consumer.js',end:consumer.lastIndexOf('observed')+8});
assert.equal(total.type,'number');console.log('NORMAL_NAMED_TYPE '+total.type);
const label=await ask(normal,{type:'type',file:'consumer.js',end:consumer.lastIndexOf('label')+5});
assert.equal(label.type,'string');console.log('NORMAL_DEFAULT_TYPE '+label.type);
const ex=await ask(normal,{type:'exports',file:'named.js'});
assert.deepEqual(Object.keys(ex.props),['total']);console.log('NORMAL_EXPORTS '+Object.keys(ex.props));
const files={'a.js':'export const item=1; export default 9;','b.js':'export const item="s";','barrel.js':'export * from "./a"; export * from "./b";'};
const gap=open(files),current=await ask(gap,{type:'exports',file:'barrel.js'});
// Record the existing behavior, separately from the future corrected cases.
assert.ok(Object.hasOwn(current.props,'item'));
assert.ok(Object.hasOwn(current.props,'default'));
console.log('GAP_REPRODUCED '+JSON.stringify(current));
console.log('BASELINE_OK');
