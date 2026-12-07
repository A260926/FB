const {test}=require('node:test');
const assert=require('node:assert/strict');
const {createRouter,createMemoryHistory}=require('../.build/index.js');
function app(){
 const loads=[];
 const history=createMemoryHistory({initialEntries:['/a','/b','/c'],initialIndex:2});
 const router=createRouter({history,routes:[{id:'page',path:'/:id',loader:({request})=>{const p=new URL(request.url).pathname;loads.push(p);return p;}}],hydrationData:{loaderData:{page:'/c'}}}).initialize();
 async function idle(path){
  if(router.state.location.pathname===path&&router.state.navigation.state==='idle')return;
  await new Promise((resolve,reject)=>{const timer=setTimeout(()=>{unsubscribe();reject(new Error('navigation timeout '+path));},2000);const unsubscribe=router.subscribe(s=>{if(s.location.pathname===path&&s.navigation.state==='idle'){clearTimeout(timer);unsubscribe();resolve();}});});
 }
 return {router,history,loads,idle};
}

test('real memory history PUSH REPLACE POP preserves route state and position',async()=>{
 const {router,history,loads,idle}=app();
 try{
  await router.navigate('/d',{state:{panel:4}});
  assert.equal(history.index,3);assert.equal(history.location.state.panel,4);
  await router.navigate('/e',{replace:true,state:{panel:5}});
  assert.equal(history.index,3);assert.equal(history.location.state.panel,5);
  router.navigate(-1);await idle('/c');assert.equal(history.index,2);
  router.navigate(1);await idle('/e');assert.equal(history.index,3);
  assert.deepEqual(loads,['/d','/e','/c','/e']);
  console.log('OBS memory push-replace-pop path=/e index=3 state.panel=5 loads=/d,/e,/c,/e');
 }finally{router.dispose();}
});

test('single blocker restores memory POP then proceeds once or resets',async()=>{
 const {router,history,loads,idle}=app();
 try{
  router.getBlocker('editor',()=>true);
  router.navigate(-1);
  const blocked=router.state.blockers.get('editor');
  assert.equal(blocked.state,'blocked');assert.equal(blocked.location.pathname,'/b');
  assert.equal(history.index,2);assert.equal(router.state.location.pathname,'/c');assert.deepEqual(loads,[]);
  blocked.proceed();await idle('/b');
  assert.equal(history.index,1);assert.deepEqual(loads,['/b']);
  router.navigate(1);assert.equal(router.state.blockers.get('editor').state,'blocked');
  assert.equal(history.index,1);router.state.blockers.get('editor').reset();
  assert.equal(router.state.location.pathname,'/b');assert.equal(router.state.blockers.get('editor').state,'unblocked');
  console.log('OBS memory single-blocker path=/b index=1 loads=/b blocker=unblocked');
 }finally{router.dispose();}
});
