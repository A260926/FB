const test=require('node:test');
const assert=require('node:assert/strict');
const {createRealm,area,pointer,touch}=require('../tools/runtime.cjs');
test('PointerEventInput drives ordinary pan, cancellation and next session',()=>{
 const r=createRealm(), H=r.Hammer,el=area(r);
 const manager=new H.Manager(el,{inputClass:H.PointerEventInput,recognizers:[[H.Pan,{threshold:1}]]});
 const events=[];manager.on('panstart pancancel panend',e=>events.push(e.type));
 pointer(r,el,'pointerdown',1,0);r.clock.tick(30);pointer(r,el,'pointermove',1,20);pointer(r,el,'pointercancel',1,20);
 assert.deepEqual(events,['panstart','pancancel']);assert.equal(manager.input.store.length,0);
 pointer(r,el,'pointerdown',2,50);r.clock.tick(30);pointer(r,el,'pointermove',2,70);pointer(r,el,'pointerup',2,70);
 assert.deepEqual(events,['panstart','pancancel','panstart','panend']);assert.equal(manager.input.store.length,0);
 console.log('POINTER_NORMAL_OK start,cancel,start,end store=0');manager.destroy();
});
test('TouchInput drives two-finger pinch and drains target ids',()=>{
 const r=createRealm(),H=r.Hammer,el=area(r);
 const manager=new H.Manager(el,{inputClass:H.TouchInput,recognizers:[[H.Pinch,{enable:true,threshold:0.01}]]});
 const scales=[];manager.on('pinchstart',e=>scales.push(e.scale));
 touch(r,el,'touchstart',[[1,0],[2,10]],[[1,0],[2,10]]);r.clock.tick(30);
 touch(r,el,'touchmove',[[2,20],[1,0]],[[2,20]]);
 assert.equal(scales.length,1);assert.equal(scales[0],2);
 touch(r,el,'touchend',[],[[1,0],[2,20]]);assert.equal(Object.keys(manager.input.targetIds).length,0);
 console.log('TOUCH_NORMAL_OK pinchscale=2 targetIds=0');manager.destroy();
});
test('Press uses deterministic time and destroy clears pending timer',()=>{
 const r=createRealm(),H=r.Hammer,el=area(r);
 const manager=new H.Manager(el,{inputClass:H.PointerEventInput,recognizers:[[H.Press,{time:100}]]});
 const events=[];manager.on('press pressup',e=>events.push(e.type));
 pointer(r,el,'pointerdown',1,10);r.clock.tick(99);assert.equal(events.length,0);
 r.clock.tick(2);assert.deepEqual(events,['press']);pointer(r,el,'pointerup',1,10);assert.deepEqual(events,['press','pressup']);
 pointer(r,el,'pointerdown',2,10);manager.destroy();r.clock.tick(1000);assert.deepEqual(events,['press','pressup']);assert.equal(r.clock.pending(),0);
 console.log('TIMER_NORMAL_OK press,pressup destroy-pending=0');
});
test('Describe current suspension capability without asserting future support',()=>{
 const r=createRealm(),H=r.Hammer,el=area(r),manager=new H.Manager(el,{recognizers:[]});
 console.log('CAPABILITY_OBSERVATION suspend='+typeof manager.suspend+' resume='+typeof manager.resume);manager.destroy();
});
