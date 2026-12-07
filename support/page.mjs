import * as core from '/src/index.js';import {render,insert} from '/web/client.js';
const solid={...core,render,insert};
export const deferred=()=>{let resolve,reject;const promise=new Promise((r,j)=>{resolve=r;reject=j});return {promise,resolve,reject}};
export const flush=async()=>{for(let i=0;i<8;i++)await Promise.resolve();await new Promise(r=>setTimeout(r,10))};
function section(){const el=document.createElement('section');document.querySelector('#mount').append(el);return el}
export async function main(mode){const lines=[];let count=0;const check=(c,label)=>{if(!c)throw Error(label);count++;lines.push('ASSERT '+label)};const unhandled=[];const listener=e=>{unhandled.push(e.reason);e.preventDefault()};window.addEventListener('unhandledrejection',listener);
 try{
 const fixture=await fetch('/fixtures/work.json').then(r=>r.json());
 // Original synchronous boundary, real reactive DOM, reset, cleanup.
 const m=section(),boom=new Error('sync-child');let first=true,reset,seen,clean=0,builds=0;
 const dispose=render(()=>core.ErrorBoundary({fallback:(err,r)=>{seen=err;reset=r;return 'fallback:'+err.message},get children(){builds++;core.onCleanup(()=>clean++);if(first){first=false;throw boom}return 'ready:'+fixture.context.project}}),m);
 check(m.textContent==='fallback:sync-child','production ErrorBoundary renders fallback DOM');check(seen===boom,'synchronous boundary preserves Error identity');check(clean===1,'failed children owner cleanup runs once');reset();await flush();check(m.textContent==='ready:manual'&&builds===2,'reset rebuilds children through real DOM renderer');dispose();check(clean===2,'DOM renderer disposal cleans rebuilt owner');m.remove();
 // Existing resource: rejection is stored and only enters boundary when read.
 const rMount=section(),gate=deferred();let read,resourceOwner,resourceReset,resourceError,resourceClean=0;
 const rDispose=render(()=>core.ErrorBoundary({fallback:(err,r)=>{resourceError=err;resourceReset=r;return 'resource:'+err.message},get children(){core.onCleanup(()=>resourceClean++);const [r]=core.createResource(()=>gate.promise);read=r;resourceOwner=core.getOwner();return 'unread'}}),rMount);
 const resourceBoom=new Error(fixture.children[1].error);gate.reject(resourceBoom);await flush();check(read.state==='errored'&&read.error===resourceBoom,'resource Promise failure stored by production resource');check(rMount.textContent==='unread'&&resourceError===undefined,'unread resource does not enter boundary');
 core.runWithOwner(resourceOwner,()=>core.createComputed(()=>read()));await flush();check(resourceError===resourceBoom&&rMount.textContent==='resource:preview-unavailable','resource read delivers same Error to boundary DOM');check(resourceClean===1,'resource error retires children owner');
 resourceReset();await flush();check(rMount.textContent==='unread','resource boundary reset renders fresh child');rDispose();check(resourceClean===2,'resource scope final disposal cleans once');rMount.remove();
 // Parent boundary receives an inner fallback error, not the original child error.
 const nestedMount=section(),innerError=new Error('inner'),outerError=new Error('fallback-failed');let outerSeen;
 const nestedDispose=render(()=>core.ErrorBoundary({fallback:(err)=>{outerSeen=err;return 'outer:'+err.message},get children(){return core.ErrorBoundary({fallback:(err)=>{if(err!==innerError)throw Error('wrong inner error');throw outerError},get children(){throw innerError}})}}),nestedMount);
 check(outerSeen===outerError&&nestedMount.textContent==='outer:fallback-failed','nested fallback throw reaches parent with exact Error');nestedDispose();nestedMount.remove();
 // runWithOwner retains provider context and restores ambient owner/listener.
 const C=core.createContext('default');let saved,release,contextClean=0;
 core.createRoot(d=>{release=d;C.Provider({value:fixture.context.tenant,get children(){saved=core.getOwner();core.onCleanup(()=>contextClean++);return 'context'}})});
 const beforeOwner=core.getOwner(),beforeListener=core.getListener();let contextValue,insideOwner;
 core.runWithOwner(saved,()=>{contextValue=core.useContext(C);insideOwner=core.getOwner()});check(contextValue==='north'&&insideOwner===saved,'runWithOwner restores real provider context');check(core.getOwner()===beforeOwner&&core.getListener()===beforeListener,'runWithOwner restores ambient owner and listener');release();check(contextClean===1,'provider cleanup remains owned by root');
 await flush();check(unhandled.length===0,'existing resource and boundary paths consume rejection');lines.push('SOLID_BASELINE_BOUNDARY_RESOURCE_OWNER_DOM_PASS');
 if(mode==='target'){
  const tests=await import('/test/owned-tasks.mjs');if(typeof tests.run!=='function')throw Error('test must export run');const mount=section(),before=count;await tests.run({solid,check,mount,flush,deferred,fixture});if(count-before<10)throw Error('target needs at least ten assertions');mount.remove();
  const example=await import('/examples/tasks.mjs');if(typeof example.mountDemo!=='function')throw Error('example must export mountDemo');const demo=section(),cleanup=await example.mountDemo({solid,mount:demo,fixture});if(typeof cleanup!=='function')throw Error('mountDemo must return cleanup');check(demo.childNodes.length>0,'task example mounts actual browser UI');cleanup();demo.remove();await flush();check(unhandled.length===0,'target has no unhandled rejection');lines.push('SOLID_OWNED_TASKS_TARGET_PASS');
 }
 if(mode==='demo'){
  const demo=section();if(typeof core.createTask==='function'){const example=await import('/examples/tasks.mjs');await example.mountDemo({solid,mount:demo,fixture})}else existingDemo(demo,fixture);document.querySelector('#result').textContent=lines.join('\n');return
 }
 document.querySelector('#result').textContent=lines.join('\n');await fetch('/report',{method:'POST',body:JSON.stringify({ok:true,count,lines})});
 }catch(e){document.querySelector('#result').textContent=e.stack;await fetch('/report',{method:'POST',body:JSON.stringify({ok:false,count,lines,error:e.stack})})}finally{window.removeEventListener('unhandledrejection',listener)}}
function existingDemo(mount,fixture){const controls=document.createElement('div'),body=document.createElement('div');mount.append(controls,body);let fail,reset;render(()=>core.ErrorBoundary({fallback:(e,r)=>{reset=r;return 'fallback: '+e.message},get children(){const gate=deferred();fail=()=>gate.reject(new Error(fixture.children[1].error));const [r]=core.createResource(()=>gate.promise);return ()=>r()||'waiting for resource'}}),body);for(const [label,fn] of [['Reject resource',()=>fail()],['Reset',()=>reset?.()]]){const b=document.createElement('button');b.textContent=label;b.onclick=fn;controls.append(b)}const note=document.createElement('p');note.textContent='Existing resource example. Add createTask and examples/tasks.mjs for the task-tree demo.';mount.append(note)}
