import assert from 'node:assert/strict';
import {randomUUID} from 'node:crypto';
// Fixed observer: these capabilities call the production consumer, never implement effectLatest.
export async function runCases(runTests) {
  assert.equal(typeof runTests,'function','export async runTests({test})');
  const jobs=[],names=new Set();let accepting=true;
  const test=(name,body)=>{
    assert(accepting,'register tests before runTests returns');
    assert(typeof name==='string'&&name.length>0&&!names.has(name));names.add(name);
    assert.equal(typeof body,'function');jobs.push({name,body});
  };
  await runTests({test});accepting=false;assert(jobs.length>=4,'at least four cases');
  let total=0;
  for(const {name,body} of jobs) {
    let checks=0,active=true;
    const counted=fn=>(...args)=>{assert(active,'late assertion');checks++;return fn(...args)};
    const check=Object.assign(counted(assert),{equal:counted(assert.equal),deepEqual:counted(assert.deepEqual),rejects:counted(assert.rejects)});
    await body(check);active=false;assert(checks>0,'zero assertions in '+name);total+=checks;
  }
  return {cases:jobs.length,assertions:total};
}
export async function runObservedExample(runExample) {
  assert.equal(typeof runExample,'function');
  const {mountLatestPreview}=await import('../app/latest-preview.mjs');
  const {createDocumentStores}=await import('../app/stores.mjs');
  const {recordRoot,recordResource}=await import('../tests/record-root.mjs');
  const nonce=randomUUID(),views=[],releases=new Set(),acquired=[],sessions=[];
  let serial=0;
  const openPreview=(text,theme)=>{
    const stores=createDocumentStores(text,theme),root=recordRoot();
    const replace=root.replaceChildren.bind(root);
    root.replaceChildren=(...nodes)=>{replace(...nodes);views.push(root.textContent)};
    const panel=mountLatestPreview(root,stores,{render:async(t,h)=>{
      const id=++serial;acquired.push({id,t,h});
      return recordResource(nonce+':'+id+':'+h+':'+t,()=>{assert(!releases.has(id),'double release');releases.add(id)});
    },report:error=>{throw error}});
    let stopped=false;
    const session={setText:value=>stores[0].set(value),setTheme:value=>stores[1].set(value),
      async waitView(){const end=Date.now()+2000;while(root.textContent===''||!root.children.length){assert(Date.now()<end,'view timeout');await new Promise(r=>setTimeout(r,0))}return root.textContent},
      async waitChange(previous){const end=Date.now()+2000;while(root.textContent===previous||!root.children.length){assert(Date.now()<end,'view change timeout');await new Promise(r=>setTimeout(r,0))}return root.textContent},
      async stop(){await panel.stop();stopped=true},get stopped(){return stopped}};
    sessions.push(session);return session;
  };
  let result;
  try {result=await runExample({openPreview});
    assert(sessions.length>0&&sessions.every(x=>x.stopped),'example awaits stop');
    assert(views.length>=2&&new Set(views).size>=2,'two observed publications');
    assert(new Set(acquired.map(({t,h})=>JSON.stringify([t,h]))).size>=2,'two different actual inputs');
    assert(acquired.length>=2&&acquired.every(({id})=>releases.has(id)),'all acquired resources released');
    assert.deepEqual(result,{views,released:releases.size},'return observed results, not constants');
  } finally {await Promise.all(sessions.map(x=>x.stop()))}
  return result;
}
