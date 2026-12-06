const assert=require('node:assert/strict');
const {setup}=require('./scenario.cjs');
function run(){
 const {desktop,main,a,ar,b,c,br,cr}=setup();
 const bw=b.getWindow(),cw=c.getWindow(),bl=b.getGlInstance(),cl=c.getGlInstance(),bc=br.bound[0],cc=cr.bound[0];
 const before=desktop.realms.length;
 a.popIn();desktop.tick();desktop.tick();desktop.tick();
 assert.equal(a.getWindow().closed,true);assert.equal(bw.closed,false,'B must survive A pop-in');assert.equal(cw.closed,false,'C must survive A pop-in');
 assert.equal(desktop.realms.length,before,'No replacement native window');
 assert.equal(b.getGlInstance(),bl);assert.equal(c.getGlInstance(),cl);assert.equal(br.bound[0],bc);assert.equal(cr.bound[0],cc);
 assert.equal(main.layout.openPopouts.length,2);assert.equal(ar.layout.openPopouts.length,0);
 const saved=main.layout.saveLayout();assert.equal(saved.openPopouts.length,2);
 assert.deepEqual([...saved.openPopouts.map(p=>p.root.componentState.value)].sort(),[202,303]);
 const seen=[0,0,0];[main.layout,bl,cl].forEach((l,i)=>l.eventHub.on('userBroadcast',()=>seen[i]++));
 bl.eventHub.emitUserBroadcast('from-B');assert.deepEqual(seen,[1,1,1]);
 main.layout.eventHub.emitUserBroadcast('from-M');assert.deepEqual(seen,[2,2,2]);
 const returned=main.layout.rootItem.contentItems.find(item=>item.isRow);
 assert.ok(returned,'A returns inside its original main row');
 b.popIn();desktop.tick();desktop.tick();
 assert.equal(bw.closed,true);assert.equal(cw.closed,false);assert.equal(main.layout.openPopouts.length,1);
 function descendants(item){return [item,...item.contentItems.flatMap(descendants)];}
 assert.equal(descendants(returned).filter(item=>item.isComponent&&item.toConfig().componentState.value===202).length,1);
 main.layout.closeAllOpenPopouts();desktop.tick();desktop.tick();assert.equal(cw.closed,true);
 return {survivingWindows:2,duplicateWindows:0,broadcastReceipts:6,returnedValue:202};
}
if(require.main===module)console.log(JSON.stringify(run()));
module.exports={run};
