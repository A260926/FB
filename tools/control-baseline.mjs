import vm from 'node:vm';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
// This is explicitly a local-control-flow fixture. It does not verify browser layout or gestures.
let serial=0;const raf=new Map();const document={};
function box(parent,width,height,contentWidth,contentHeight){let x=0,y=0;return{parentNode:parent,clientWidth:width,clientHeight:height,scrollWidth:contentWidth,scrollHeight:contentHeight,clientLeft:0,clientTop:0,getBoundingClientRect:()=>({left:0,top:0}),get scrollLeft(){return x},set scrollLeft(v){x=Math.max(0,Math.min(contentWidth-width,v))},get scrollTop(){return y},set scrollTop(v){y=Math.max(0,Math.min(contentHeight-height,v))}};}
document.documentElement=box(null,1000,800,1000,800);document.body=box(document.documentElement,1000,800,1000,800);
const outer=box(document.body,400,300,1000,1000),inner=box(outer,300,200,700,800),hover={parentNode:inner};
const context={document,window:{innerWidth:1000,innerHeight:800,requestAnimationFrame(fn){raf.set(++serial,fn);return serial},cancelAnimationFrame(id){raf.delete(id)}},getComputedStyle:()=>({overflowX:'auto',overflowY:'auto'})};
vm.createContext(context);vm.runInContext(await readFile(new URL('../vendor/scroll-behaviour.js',import.meta.url),'utf8'),context);
const hook=context.MobileDragDrop.scrollBehaviourDragImageTranslateOverride;const calls=[];const translate=(x,y)=>calls.push({x,y});
function frame(){const callbacks=[...raf.values()];raf.clear();for(const fn of callbacks)fn();}
hook({}, {x:150,y:190},hover,translate);frame();
assert.equal(inner.scrollTop,49);assert.equal(outer.scrollTop,0);assert.deepEqual(calls,[{x:0,y:0}]);
hook(undefined,undefined,undefined,()=>{});assert.equal(raf.size,0);
inner.scrollTop=597;hook({}, {x:150,y:190},hover,translate);frame();
assert.equal(inner.scrollTop,600);assert.equal(outer.scrollTop,0);assert.equal(raf.size,0);
hook(undefined,undefined,undefined,()=>{});
console.log(JSON.stringify({tag:'BASELINE_CONTROL_FLOW',singleDelta:49,remainingCapacityConsumed:3,outerDelta:0,callbackCount:calls.length,pendingFrames:raf.size,scope:'upstream scroll hook numeric control flow only; browser interaction unverified'}));
