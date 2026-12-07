'use strict';
const assert=require('node:assert/strict'),path=require('node:path');
const {launch}=require('./browser.cjs'),{bundle}=require('./build.cjs');
(async()=>{const browser=await launch({root:path.resolve(__dirname,'..'),routes:{'/runtime.js':(q,r)=>{r.setHeader('Content-Type','text/javascript');r.end(bundle());}}});
try {
 await browser.navigate('/support/baseline.html');await browser.until('window.ready===true');
 const pos=await browser.evaluate('(()=>{let a=document.getElementById("a").getBoundingClientRect(),c=document.getElementById("c").getBoundingClientRect();return {x:a.left+30,y:a.top+25,tx:c.left+35,ty:c.bottom+20};})()');
 const mouse=(type,x,y,down)=>browser.send('Input.dispatchMouseEvent',{type,x,y,button:type==='mouseMoved'?'none':'left',buttons:down?1:0,clickCount:type==='mouseMoved'?0:1});
 await mouse('mouseMoved',pos.x,pos.y,false);await mouse('mousePressed',pos.x,pos.y,true);await mouse('mouseMoved',pos.x+12,pos.y+12,true);await browser.until('drake.dragging');await mouse('mouseMoved',pos.tx,pos.ty,true);await mouse('mouseReleased',pos.tx,pos.ty,false);
 const moved=await browser.evaluate('({left:[...left.children].map(x=>x.id),right:[...right.children].map(x=>x.id),events,mirror:document.querySelectorAll(".gu-mirror").length,dragging:drake.dragging})');
 assert.deepEqual(moved.left,['b']);assert.deepEqual(moved.right,['c','a']);assert.equal(moved.events.filter(x=>x==='drop').length,1);assert.equal(moved.mirror,0);assert.equal(moved.dragging,false);
 console.log('BASELINE_POINTER_TRANSFER_OK '+JSON.stringify(moved));
 const canceled=await browser.evaluate('(()=>{events.length=0;drake.start(a);left.appendChild(a);drake.cancel(true);return {parent:a.parentNode.id,events,dragging:drake.dragging};})()');
 assert.equal(canceled.parent,'right');assert.equal(canceled.dragging,false);assert.equal(canceled.events.filter(x=>x==='cancel').length,1);console.log('BASELINE_CANCEL_RESTORE_OK');
 await browser.evaluate('drake.destroy()');console.log('BASELINE_PRODUCTION_SOURCE_OK');
}finally{await browser.close();}})().catch(e=>{console.error(e.stack);process.exitCode=1;});
