'use strict';
const assert = require('node:assert/strict');
const { JSDOM } = require('./node_modules/jsdom');
const { buildSync } = require('./node_modules/esbuild');
const bundle = buildSync({entryPoints:['src/lib/index.js'],bundle:true,write:false,format:'iife',globalName:'PTRModule',platform:'browser'}).outputFiles[0].text;
const wait = ms => new Promise(resolve=>setTimeout(resolve,ms));
async function until(fn) { for(let i=0;i<100;i++){if(fn())return;await wait(10);}throw new Error('Timed out waiting for normal refresh completion'); }
async function check(completion) {
 const dom=new JSDOM('<main id="area"><p id="text">An article</p></main>',{runScripts:'outside-only'});
 const w=dom.window;w.eval(bundle);
 try {
  const ptr=w.PTRModule.default;let refreshes=0;let finish;
  const refresh=completion==='sync'?function(){refreshes++;}:completion==='callback'?function(done){refreshes++;finish=done;}:function(){refreshes++;return new Promise(resolve=>{finish=resolve;});};
  const h=ptr.init({mainElement:'#area',triggerElement:'#area',refreshTimeout:10,shouldPullToRefresh(){return this.mainElement.scrollTop===0;},onRefresh:refresh});
  const target=w.document.querySelector('#text');
  const fire=(type,y)=>target.dispatchEvent(new w.TouchEvent(type,{bubbles:true,cancelable:true,touches:type==='touchend'?[]:[{identifier:1,target,screenY:y,clientY:y}],changedTouches:[{identifier:1,target,screenY:y,clientY:y}]}));
  fire('touchstart',100);fire('touchmove',140);
  assert.ok(h.ptrElement.classList.contains('ptr--pull'));assert.equal(h.ptrElement.querySelector('.ptr--text').textContent,'Pull down to refresh');
  fire('touchmove',200);fire('touchmove',260);fire('touchmove',260);
  assert.ok(h.ptrElement.classList.contains('ptr--release'));assert.equal(h.ptrElement.querySelector('.ptr--text').textContent,'Release to refresh');
  const height=parseFloat(h.ptrElement.style.minHeight);assert.equal(height,80);
  fire('touchend',260);assert.equal(h.ptrElement.style.minHeight,'50px');assert.equal(h.ptrElement.querySelector('.ptr--text').textContent,'Refreshing');
  await until(()=>refreshes===1);assert.equal(refreshes,1);
  if(finish){assert.ok(h.ptrElement.classList.contains('ptr--refresh'));finish();}
  await until(()=>!w.document.querySelector('.ptr--ptr'));assert.equal(h.ptrElement,null);
  console.log(`PTR_BASELINE completion=${completion} releaseHeight=${height} refreshHeight=50 refreshes=${refreshes} indicator=removed`);
 } finally {w.close();}
}
(async()=>{for(const kind of ['sync','callback','promise'])await check(kind);})().catch(e=>{console.error(e);process.exitCode=1;});
