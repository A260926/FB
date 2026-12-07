import assert from 'node:assert/strict';
import {readFile,writeFile,mkdir,rm} from 'node:fs/promises';
import vm from 'node:vm';
await mkdir('out',{recursive:true});await rm('out/baseline.json',{force:true});
for(const file of ['floating-ui.core.umd.js','floating-ui.dom.umd.js'])vm.runInThisContext(await readFile(new URL('../vendor/'+file,import.meta.url),'utf8'),{filename:file});
const realCompute=FloatingUIDOM.computePosition;
let y=30,calls=0;
const platform={
  async getElementRects(){calls++;return {reference:{x:20,y,width:60,height:20},floating:{x:0,y:0,width:100,height:40}};},
  async getClippingRect(){return {x:0,y:0,width:800,height:600};},
  async getDimensions(){return {width:100,height:40};},
  async isElement(){return false;},async isRTL(){return false;}
};
FloatingUIDOM.computePosition=(a,b,opts)=>realCompute(a,b,{...opts,platform});
const {createInspector}=await import('../app/inspector.mjs');
const anchor={},panel={style:{},dataset:{},hidden:true,remove(){this.removed=true;}};
const inspector=createInspector(anchor,panel);
await inspector.open();assert.equal(panel.style.left,'20px');assert.equal(panel.style.top,'58px');assert.equal(panel.hidden,false);assert.equal(panel.dataset.placement,'bottom-start');
y=60;await inspector.position();assert.equal(panel.style.top,'88px');assert.equal(calls,2);
inspector.close();y=90;await inspector.position();assert.equal(panel.hidden,true);assert.equal(panel.style.top,'88px');assert.equal(calls,2);
inspector.destroy();assert.equal(panel.removed,true);
const result={ok:true,suite:'CHECK:baseline',cases:3,assertions:10,actual:{firstTop:58,afterMoveTop:88,positionCalls:calls,closed:true},scope:'Real production inspector + original Floating UI DOM/core, fixed platform measurements; does not verify browser layout or interaction'};
await writeFile('out/baseline.json',JSON.stringify(result,null,2)+'\n');console.log('BASELINE '+JSON.stringify(result));
