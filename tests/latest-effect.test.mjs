import {batch} from '../vendor/nanostores/index.js';
import {mountLatestPreview} from '../app/latest-preview.mjs';
import {createDocumentStores} from '../app/stores.mjs';
import {recordRoot,recordResource} from './record-root.mjs';

const deferred=()=>{let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b});return{promise,resolve,reject}};
const tick=()=>new Promise(resolve=>setTimeout(resolve,0));
const until=async fn=>{const end=Date.now()+3000;while(!fn()){if(Date.now()>end)throw new Error('condition timed out');await tick()}};

export async function runTests({test}) {
  test('late resource that ignores cancellation is released, never published',async check=>{
    const stores=createDocumentStores('one','light'),root=recordRoot(),renders=[],released=[];
    const render=(text,theme,{signal})=>{
      const acquire=deferred(),call={text,theme,signal,acquire};renders.push(call);
      call.resource=recordResource(`${theme}: ${text}`,()=>{released.push(text)});
      return acquire.promise; // deliberately ignores the abort signal
    };
    const panel=mountLatestPreview(root,stores,{render,report:error=>{throw error}});
    await until(()=>renders.length===1);
    stores[0].set('two');
    check(renders[0].signal.aborted,'dependency notification aborts the in-flight run immediately');
    renders[0].acquire.resolve(renders[0].resource); // stale request finally returns
    await until(()=>released.length===1);
    check.equal(root.textContent,'','stale resource must not publish');
    check.deepEqual(released,['one'],'late-acquired resource is released');
    await until(()=>renders.length===2);
    check.deepEqual([renders[1].text,renders[1].theme],['two','light'],'next run starts only after the stale one drained');
    renders[1].acquire.resolve(renders[1].resource);
    await until(()=>root.textContent==='light: two');
    check.equal(root.textContent,'light: two','fresh resource publishes');
    await panel.stop();
    check.deepEqual(released,['one','two'],'stop releases the current resource');
  });

  test('changes during async cleanup merge into one run with the latest vector',async check=>{
    const stores=createDocumentStores('a','light'),root=recordRoot(),renders=[],gates=[],cleanupsStarted=[];
    const render=(text,theme)=>{
      const gate=deferred();gates.push(gate);renders.push([text,theme]);
      return Promise.resolve(recordResource(`${theme}: ${text}`,()=>{cleanupsStarted.push(text);return gate.promise}));
    };
    const panel=mountLatestPreview(root,stores,{render,report:error=>{throw error}});
    await until(()=>root.textContent==='light: a');
    stores[0].set('b');
    await until(()=>cleanupsStarted.length===1);
    check.equal(renders.length,1,'cleanup of the old resource blocks the next run');
    stores[0].set('c');stores[0].set('d');await tick();
    check.equal(renders.length,1,'no run starts while a cleanup is still pending');
    gates[0].resolve();
    await until(()=>renders.length===2);
    check.deepEqual(renders[1],['d','light'],'queued changes merge into a single run with the latest vector');
    await until(()=>root.textContent==='light: d');
    gates[1].resolve();await panel.stop();
    check.deepEqual(cleanupsStarted,['a','d'],'intermediate values never acquire or release resources');
  });

  test('batched and same-stack updates produce single runs with complete vectors',async check=>{
    const stores=createDocumentStores('x','light'),root=recordRoot(),vectors=[];
    const panel=mountLatestPreview(root,stores,{
      render:(text,theme)=>{vectors.push([text,theme]);return Promise.resolve(recordResource(`${theme}: ${text}`))},
      report:error=>{throw error}
    });
    await until(()=>root.textContent==='light: x');
    check.deepEqual(vectors,[['x','light']],'first run reads the initial vector once');
    batch(()=>{stores[0].set('y');stores[1].set('dark')});
    await until(()=>root.textContent==='dark: y');
    check.deepEqual(vectors,[['x','light'],['y','dark']],'batch merges into one run with a complete vector');
    stores[0].set('z');stores[1].set('light'); // same synchronous stack, no batch
    await until(()=>root.textContent==='light: z');
    check.deepEqual(vectors,[['x','light'],['y','dark'],['z','light']],'same-stack notifications merge, no mixed vector');
    await panel.stop();
  });

  test('run and cleanup errors are reported and the controller recovers',async check=>{
    const stores=createDocumentStores('ok','light'),root=recordRoot(),reports=[],released=[];
    let failNext=false,bombCleanup=false;
    const render=(text,theme)=>{
      if(failNext){failNext=false;return Promise.reject(new Error('render-boom'))}
      return Promise.resolve(recordResource(`${theme}: ${text}`,()=>{
        released.push(text);
        if(bombCleanup){bombCleanup=false;throw new Error('dispose-boom')}
      }));
    };
    const panel=mountLatestPreview(root,stores,{render,report:(error,detail)=>reports.push([error.message,detail.phase])});
    await until(()=>root.textContent==='light: ok');
    failNext=true;stores[0].set('broken');
    await until(()=>reports.length===1);
    check.deepEqual(reports[0],['render-boom','run'],'callback rejection is reported with phase run');
    stores[0].set('fixed');
    await until(()=>root.textContent==='light: fixed');
    check.equal(root.textContent,'light: fixed','a later notification still starts a fresh run after a run error');
    bombCleanup=true;stores[0].set('after-cleanup-error');
    await until(()=>reports.length===2);
    check.deepEqual(reports[1],['dispose-boom','cleanup'],'cleanup throw is reported with phase cleanup');
    await until(()=>root.textContent==='light: after-cleanup-error');
    check.equal(root.textContent,'light: after-cleanup-error','controller survives a cleanup error');
    check.deepEqual(released,['ok','fixed'],'every resource so far was released exactly once');
    await panel.stop();
    check.deepEqual(released,['ok','fixed','after-cleanup-error'],'stop releases the last resource');
    check.equal(reports.length,2,'no further errors are reported');
  });

  test('stop is idempotent and a remounted controller stays independent',async check=>{
    const stores=createDocumentStores('first','light'),root=recordRoot(),released=[],errors=[];
    const gate=deferred();
    const panel=mountLatestPreview(root,stores,{
      render:text=>Promise.resolve(recordResource(`light: ${text}`,()=>{released.push(text);return gate.promise})),
      report:error=>errors.push(error)
    });
    await until(()=>root.textContent==='light: first');
    const p1=panel.stop(),p2=panel.stop();
    check.equal(p1,p2,'stop returns the same promise every time');
    check.deepEqual(stores.map(s=>s.lc),[0,0],'stop unsubscribes all sources synchronously');
    stores[0].set('ignored'); // must not reach the stopped controller
    let settled=false;p1.then(()=>{settled=true});
    await tick();
    check(!settled,'stop promise waits for the in-flight cleanup');
    check.deepEqual(released,['first'],'cleanup of the active resource has started');
    const remounted=mountLatestPreview(root,stores,{
      render:text=>Promise.resolve(recordResource(`light: ${text}`,()=>{released.push(text)})),
      report:error=>errors.push(error)
    });
    await until(()=>root.textContent==='light: ignored');
    check.equal(root.textContent,'light: ignored','new controller publishes while the old one still drains');
    gate.resolve();await p1;
    check(settled,'old stop promise resolves once its cleanup finishes');
    check.equal(root.textContent,'light: ignored','old controller disposal does not clear the new view');
    stores[0].set('again');
    await until(()=>root.textContent==='light: again');
    check.equal(root.textContent,'light: again','new controller keeps tracking the stores');
    await remounted.stop();
    check.deepEqual(released,['first','ignored','again'],'every acquired resource is released');
    check.deepEqual(errors,[],'no errors are reported');
  });
}
