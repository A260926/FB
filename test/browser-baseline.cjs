const {test}=require('node:test');
const assert=require('node:assert/strict');
const path=require('node:path');
const {openBrowser}=require('../tools/browser.cjs');

test('real Chrome history production baseline',async t=>{
 const browser=await openBrowser(path.resolve(__dirname,'..'));
 try{
  const version=await browser.version();console.log('BROWSER '+version.product+' protocol='+version.protocolVersion);
  await t.test('PUSH REPLACE back and forward coordinate route and browser index',async()=>{
   const page=await browser.page();try{const result=await page.evaluate('runCase("push-replace-pop")');assert.deepEqual(result,{name:'push-replace-pop',url:'/d',route:'/d',idx:2,loads:['/b','/c','/d','/c','/d'],lengthDelta:2});console.log('OBS push-replace-pop url=/d route=/d idx=2 lengthDelta=2 loads=/b,/c,/d,/c,/d');}finally{await page.close();}
  });
  await t.test('single blocker restores blocked POP and proceeds once or resets',async()=>{
   const page=await browser.page();try{const result=await page.evaluate('runCase("single-blocker")');assert.deepEqual(result,{name:'single-blocker',url:'/b',route:'/b',idx:1,loads:['/b'],blocker:'unblocked'});console.log('OBS single-blocker url=/b route=/b idx=1 loads=/b blocker=unblocked');}finally{await page.close();}
  });
 }finally{await browser.close();}
});
