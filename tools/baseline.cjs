'use strict';
const assert = require('node:assert/strict');
const { UIRouter } = require('../.build/src/router');
const { servicesPlugin, memoryLocationPlugin } = require('../.build/src/vanilla/plugins');
const { ResolveContext } = require('../.build/src/resolve/resolveContext');
(async()=>{
  const r=new UIRouter(); r.plugin(servicesPlugin);r.plugin(memoryLocationPlugin);
  r.urlMatcherFactory.$get();r.stateService.defaultErrorHandler(()=>{});
  let resolves=0, enters=0, exits=0, loads=0, sequence=0;
  const configs=[];
  r.stateRegistry.decorator('views', state => state.self.render ? {
    '$default':{$type:'demo',$context:state,$uiViewName:'$default',$uiViewContextAnchor:''}
  } : {});
  r.viewService._pluginapi._viewConfigFactory('demo',(path,viewDecl)=>{
    const c={$id:++sequence,path,viewDecl,loaded:false,load(){loads++;this.loaded=true;return Promise.resolve(this);}};
    configs.push(c);return c;
  });
  let shown;
  r.viewService.registerUIView({$type:'demo',id:1,name:'$default',fqn:'$default',creationContext:r.stateRegistry.root(),configUpdated(c){shown=c;}});
  r.stateRegistry.register({name:'work',url:'/work/:id'});
  r.stateRegistry.register({name:'work.board',url:'/board',render:true,
    resolve:{card:()=>({serial:++resolves})},onEnter:()=>{enters++;},onExit:()=>{exits++;}});
  r.stateRegistry.register({name:'work.inspector',url:'/inspect',render:true});
  const s=r.stateService;
  const first=s.go('work.board',{id:'7'});await first;
  const firstConfig=shown;
  const firstValue=new ResolveContext(first.transition.treeChanges().to).getResolvable('card').data;
  assert.equal(firstValue.serial,1);assert.equal(enters,1);assert.equal(loads,1);assert.ok(firstConfig.loaded);
  await s.go('work.inspector');assert.equal(exits,1);assert.notEqual(shown,firstConfig);
  const second=s.go('work.board');await second;
  const secondValue=new ResolveContext(second.transition.treeChanges().to).getResolvable('card').data;
  assert.equal(resolves,2);assert.equal(enters,2);assert.equal(loads,3);assert.notEqual(shown,firstConfig);assert.notEqual(secondValue,firstValue);
  assert.equal(s.href('work.board',{id:'7'}),'#/work/7/board');
  assert.equal(r.urlService.url(),'/work/7/board');
  const prior=shown;
  const unhook=r.transitionService.onBefore({to:'work.inspector'},()=>false);
  await assert.rejects(s.go('work.inspector'));
  assert.equal(shown,prior);assert.equal(s.current.name,'work.board');assert.equal(exits,1);
  unhook();
  console.log('board_resolves=2 board_enters=2 board_exits=1');
  console.log('view_loads=3 reused_view=false reused_resolve=false');
  console.log('current=work.board url=/work/7/board rejected_transition_preserved=true');
  r.dispose();
})().catch(e=>{console.error(e);process.exitCode=1;});
