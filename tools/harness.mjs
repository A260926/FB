import {createRig} from './rig.mjs';
const mode=new URL(location.href).searchParams.get('mode')||'baseline';
let total=0;const cases=[];
function check(condition,label){if(!condition)throw Error(label||'assertion failed');total++;}
const groups=new Map();check.group=async(name,fn)=>{if(groups.has(name))throw Error('duplicate group '+name);const start=total;await fn();groups.set(name,total-start);if(total-start<2)throw Error('group '+name+' needs two assertions');};
async function runModule(path,min){const mod=await import(path);if(typeof mod.default!=='function')throw Error(`${path}: default async function required`);const before=total;const rig=await createRig();try{const data=await mod.default({rig,check});if(total-before<min)throw Error(`${path}: insufficient assertions`);cases.push({path,assertions:total-before,data});}finally{rig.end();}}
try{
  if(mode==='baseline')await runModule('./baseline.browser.mjs',6);
  else {
    await runModule('./consumer.browser.mjs',6);
    await runModule('../tests/scroll-chain.browser.mjs',6);
    for(const name of ['budget','barriers','lifetime'])if(!groups.has(name))throw Error('missing group '+name);
    const sample=await import('../examples/scroll-chain.mjs');
    if(typeof sample.mount!=='function'||typeof sample.run!=='function')throw Error('example mount/run required');
    const rig=await createRig();const before=total;
    try{const data=await sample.run({rig,check});if(total-before<2)throw Error('example requires two assertions');if(!data||typeof data!=='object'||!data.scroll||!data.dropTarget)throw Error('example requires actual scroll and dropTarget');cases.push({path:'examples/scroll-chain.mjs',data,assertions:total-before});}finally{rig.end();}
    const host=document.createElement('section');document.body.append(host);await sample.mount(host);if(host.children.length===0)throw Error('example mount has no visible content');
  }
  window.__result={ok:true,mode,total,cases};
}catch(error){window.__result={ok:false,mode,error:String(error.stack||error)};}
