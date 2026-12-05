'use strict';
const assert = require('node:assert/strict');
const { createRouter, transitionPath } = require('../.build/node_modules/router5');
const browserPlugin = require('../.build/node_modules/router5-plugin-browser').default;
const records = [];
let current, pop;
const browser = {
  getLocation: () => '/work/7/search?tags=b&tags=a',
  getState: () => current,
  getHash: () => '', getBase: () => '',
  addPopstateListener(fn) { pop = fn; return () => { pop = null; }; },
  replaceState(state, title, url) { current = structuredClone(state); records.push({ op: 'replace', url, state: current }); },
  pushState(state, title, url) { current = structuredClone(state); records.push({ op: 'push', url, state: current }); }
};
let enters = 0;
const router = createRouter([
  {name:'work',path:'/work/:workspace',children:[{name:'search',path:'/search?tags',canActivate:()=>()=>{enters++;return true;}}]},
  {name:'legacy',path:'/legacy/:n',encodeParams:p=>({n:String(p.count)}),decodeParams:p=>({count:Number(p.n)})}
]);
router.usePlugin(browserPlugin({}, browser));
const start = () => new Promise((resolve,reject)=>router.start((e,s)=>e?reject(e):resolve(s)));
const nav = (params) => new Promise((resolve,reject)=>router.navigate('work.search',params,(e,s)=>e?reject(e):resolve(s)));
(async()=>{
  assert.equal(router.buildPath('legacy',{count:12}),'/legacy/12');
  assert.equal(router.matchPath('/legacy/12').params.count,12);
  assert.equal(router.buildUrl('work.search',{workspace:'7',tags:['a','b']}),'/work/7/search?tags=a&tags=b');
  const first=await start();
  assert.equal(first.name,'work.search'); assert.equal(first.params.workspace,'7');
  assert.deepEqual(first.params.tags,['b','a']); assert.equal(enters,1);
  assert.equal(records.length,1);
  const restored=structuredClone(records[0].state);
  const next=await nav({workspace:'8',tags:['c']});
  assert.equal(enters,2); assert.equal(records.at(-1).op,'push');
  assert.equal(next.path,'/work/8/search?tags=c');
  const left=router.matchPath('/work/8/search?tags=a&tags=b');
  const right=router.matchPath('/work/8/search?tags=a&tags=b');
  assert.equal(router.areStatesEqual(left,right,false),false);
  assert.deepEqual(transitionPath(right,left).toActivate,['work.search']);
  pop({state:restored});
  assert.equal(router.getState().params.workspace,'7');
  assert.equal(enters,3); assert.equal(records.length,3);
  console.log('legacy_count=12');
  console.log('route=work.search workspace=7 tags=b,a');
  console.log('array_identity_equal=false activate=work.search');
  console.log('history_entries=3 child_enters=3');
  router.stop();
})().catch(e=>{console.error(e);process.exitCode=1;});
