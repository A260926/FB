"use strict";
const assert=require('node:assert/strict');
module.exports=async()=>{
  const {UIRouter}=require('../.build/src/router');
  const {servicesPlugin,memoryLocationPlugin}=require('../.build/src/vanilla/plugins');
  const {ResolveContext}=require('../.build/src/resolve/resolveContext');
  const r=new UIRouter();r.plugin(servicesPlugin);r.plugin(memoryLocationPlugin);r.urlMatcherFactory.$get();
  let count=0,exits=0;
  r.stateRegistry.register({name:'work',url:'/work/:id'});
  r.stateRegistry.register({name:'work.board',url:'/board',keepAlive:true,resolve:{data:()=>({count:++count})},onExit:()=>{exits++;}});
  r.stateRegistry.register({name:'work.inspector',url:'/inspect'});
  const a=r.stateService.go('work.board',{id:'7'});await a;
  const original=new ResolveContext(a.transition.treeChanges().to).getResolvable('data').data;
  await r.stateService.go('work.inspector');
  const b=r.stateService.go('work.board');await b;
  const returned=new ResolveContext(b.transition.treeChanges().to).getResolvable('data').data;
  assert.equal(count,1);assert.equal(exits,0);assert.equal(returned,original);r.dispose();
};
