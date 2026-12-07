import test from 'node:test';
import assert from 'node:assert/strict';
import { createRouter } from '../packages/router/router.ts';
import { createMemoryHistory } from '../packages/router/history.ts';
import { redirect } from '../packages/router/utils.ts';
const deferred = () => { let resolve; const promise = new Promise(r => resolve=r); return {promise,resolve}; };
function rig(children, options={}) {
  const history=createMemoryHistory({initialEntries:['/safe'],...options});
  const router=createRouter({history,routes:[{id:'root',path:'/',hasErrorBoundary:true,children:[
    {id:'safe',path:'safe',loader:()=>({page:'safe'})},
    {id:'desk',path:'desk',children}
  ]}],hydrationData:{loaderData:{safe:{page:'safe'}}}}).initialize();
  return {history,router};
}
test('nested relative redirects use route context and commit once',async()=>{
  const calls=[];
  const {router,history}=rig([
    {id:'old',path:'old',loader:()=>{calls.push('old');return redirect('../middle');}},
    {id:'middle',path:'middle',loader:()=>{calls.push('middle');return redirect('../final?tab=2#done');}},
    {id:'final',path:'final',loader:({request})=>({url:request.url})}
  ]);
  try {
    await router.navigate('/desk/old');
    assert.equal(router.state.location.pathname,'/desk/final');
    assert.equal(router.state.location.search,'?tab=2');
    assert.equal(router.state.location.hash,'#done');
    assert.deepEqual(router.state.matches.map(m=>m.route.id),['root','desk','final']);
    assert.equal(router.state.loaderData.final.url,'http://localhost/desk/final?tab=2');
    assert.deepEqual(calls,['old','middle']); assert.equal(history.index,1);
    assert.equal(router.state.historyAction,'PUSH'); assert.equal(router.state.errors,null);
    console.log('BASELINE_NESTED_REDIRECT_COMMIT',history.index,router.state.location.pathname);
  } finally { router.dispose(); }
});
test('307 really invokes destination action with the submitted body',async()=>{
  let received;
  const {router,history}=rig([
    {id:'submit',path:'submit',action:()=>redirect('../accept',307)},
    {id:'accept',path:'accept',action:async({request})=>{received={method:request.method,body:await request.text()};return {saved:true};},loader:()=>({ready:true})}
  ]);
  try {
    await router.navigate('/desk/submit',{formMethod:'post',formData:new URLSearchParams({name:'Ada',mode:'preview'})});
    assert.equal(received.method,'POST'); assert.equal(received.body,'name=Ada&mode=preview');
    assert.equal(router.state.location.pathname,'/desk/accept'); assert.deepEqual(router.state.actionData,{accept:{saved:true}});
    assert.equal(history.index,1); assert.equal(router.state.navigation.state,'idle');
    console.log('BASELINE_307_BODY',received.method,received.body);
  } finally {router.dispose();}
});
test('POP redirect legacy behavior is visible through actual history',async()=>{
  const {router,history}=rig([
    {id:'old',path:'old',loader:()=>redirect('../final')}, {id:'final',path:'final',loader:()=>({ok:true})}
  ],{initialEntries:['/safe','/desk/old','/safe?tail=1'],initialIndex:2});
  try {
    const done=new Promise(resolve=>{const stop=router.subscribe(s=>{if(s.navigation.state==='idle'&&s.location.pathname==='/desk/final'){stop();resolve();}});});
    await router.navigate(-1); await done;
    assert.equal(history.index,2); assert.equal(history.location.pathname,'/desk/final');
    assert.equal(router.state.historyAction,'PUSH');
    console.log('BASELINE_LEGACY_POP_PUSH',history.index);
  } finally {router.dispose();}
});
test('an aborted loader cannot commit its late redirect',async()=>{
  const entered=deferred(),release=deferred();let signal;
  const {router,history}=rig([{id:'late',path:'late',loader:({request})=>{signal=request.signal;entered.resolve();return release.promise;}}, {id:'final',path:'final',loader:()=>({ok:true})}]);
  try {
    const stale=router.navigate('/desk/late'); await entered.promise;
    await router.navigate('/safe?fresh=1'); assert.equal(signal.aborted,true);
    release.resolve(redirect('../final')); await stale;
    assert.equal(router.state.location.pathname,'/safe'); assert.equal(router.state.location.search,'?fresh=1');
    assert.equal(history.index,1);assert.equal(router.state.errors,null);
    console.log('BASELINE_LATE_REDIRECT_ABORTED',history.index);
  } finally {router.dispose();}
});
