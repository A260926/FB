import assert from 'node:assert/strict';
import vm from 'node:vm';
import nj from '../index.js';

class MemoryLoader extends nj.Loader {
  constructor(templates) { super(); this.templates = templates; }
  getSource(name) {
    return Object.hasOwn(this.templates, name) ? {src:this.templates[name],path:name} : null;
  }
}
const render = (env, name, ctx={}) => new Promise((resolve,reject) =>
  env.render(name,ctx,(err,html)=>err?reject(err):resolve(html)));

const syncEnv = new nj.Environment(new MemoryLoader({
  macros:'{% macro wrap(value, tag="b") %}<{{tag}}>{{value}}</{{tag}}>{% endmacro %}',
  page:'{% from "macros" import wrap %}{{wrap(value)}}'
}), {autoescape:true});
assert.equal(syncEnv.render('page',{value:'<seed>'}), '<b>&lt;seed&gt;</b>');
assert.equal(syncEnv.renderString('{% macro f(x=3) %}{{x}}{% endmacro %}{{f()}}/{{f(x=4)}}'), '3/4');
console.log('BASELINE_SYNC_OK output=<b>&lt;seed&gt;</b> defaults=3/4');

const loads=[], filters=[];
const templates={
  page:'{% from "macros" import wrap %}{{wrap()}}',
  macros:'{% set label = "<ready>" | gate %}{% macro wrap() %}<b>{{label}}</b>{% endmacro %}'
};
class DeferredLoader extends nj.Loader {
  constructor() { super(); this.async=true; }
  getSource(name,cb) { loads.push({name,cb}); }
}
const asyncEnv = new nj.Environment(new DeferredLoader(), {autoescape:true});
asyncEnv.addFilter('gate',(value,cb)=>filters.push({value,cb}),true);
let completions=0;
const pending=new Promise((resolve,reject)=>asyncEnv.render('page',{},(err,html)=>{
  completions++; err?reject(err):resolve(html);
}));
assert.equal(loads.length,1); assert.equal(loads[0].name,'page');
const first=loads.shift(); first.cb(null,{src:templates[first.name],path:first.name});
assert.equal(loads.length,1); assert.equal(loads[0].name,'macros');
const second=loads.shift(); second.cb(null,{src:templates[second.name],path:second.name});
assert.equal(filters.length,1); assert.equal(filters[0].value,'<ready>');
assert.equal(completions,0);
filters.shift().cb(null,'<ready>');
assert.equal(await pending,'<b>&lt;ready&gt;</b>'); assert.equal(completions,1);
console.log('BASELINE_ASYNC_OK loader=page,macros filter=manual callback=1');

let initializations=0;
const diamondEnv=new nj.Environment(new MemoryLoader({
  shared:'{% set token = next() %}{% macro value() %}{{token}}{% endmacro %}',
  left:'{% from "shared" import value %}{% macro left() %}L{{value()}}{% endmacro %}',
  right:'{% from "shared" import value %}{% macro right() %}R{{value()}}{% endmacro %}',
  page:'{% from "left" import left %}{% from "right" import right %}{{left()}}/{{right()}}'
}));
diamondEnv.addGlobal('next',()=>++initializations);
assert.equal(await render(diamondEnv,'page'),'L1/R2'); assert.equal(initializations,2);
console.log('CAPABILITY_DEFAULT diamond_initializations=2 output=L1/R2');

const entries=[];
const cycleEnv=new nj.Environment(new MemoryLoader({
  a:'{% set count = enter("a") %}{% import "b" as b %}{% macro a() %}a{% endmacro %}',
  b:'{% set count = enter("b") %}{% import "a" as a %}{% macro b() %}b{% endmacro %}',
  page:'{% import "a" as a %}{{a.a()}}'
}));
cycleEnv.addGlobal('enter',name=>{
  entries.push(name);
  if(entries.length===3)throw new Error('BASELINE_CYCLE_GUARD');
  return entries.length;
});
await assert.rejects(render(cycleEnv,'page'),/BASELINE_CYCLE_GUARD/);
assert.deepEqual(entries,['a','b','a']);
console.log('CAPABILITY_DEFAULT cycle_reenters=a,b,a bounded_by_support_guard');

const sandbox={window:{}};
vm.runInNewContext(nj.precompileString('{% macro f(x) %}<i>{{x}}</i>{% endmacro %}{{f(value)}}',{name:'pre'}),sandbox);
const preEnv=new nj.Environment(new nj.PrecompiledLoader(sandbox.window.nunjucksPrecompiled),{autoescape:true});
assert.equal(await render(preEnv,'pre',{value:'<v>'}),'<i>&lt;v&gt;</i>');
console.log('BASELINE_PRECOMPILE_OK output=<i>&lt;v&gt;</i>');
