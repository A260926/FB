import test from 'node:test';
import assert from 'node:assert/strict';
import {fileURLToPath} from 'node:url';
import {readFileSync} from 'node:fs';
import {Eta} from '../src/index.ts';
const views=fileURLToPath(new URL('../demo/views/',import.meta.url));
const compact=s=>s.replace(/\s/g,'');
test('real recursive file includes and layout keep data unmodified',()=>{
 const eta=new Eta({views,cache:true,debug:true,autoTrim:false});
 const input=JSON.parse(readFileSync(new URL('../demo/input.json',import.meta.url),'utf8'));
 const before=JSON.stringify(input);
 const html=eta.render('main',input);
 assert.equal(compact(html),'<main>Root[A[A1]][B]</main>');
 assert.equal(JSON.stringify(input),before);
 const cached=eta.templatesSync.get(eta.resolvePath('main'));
 assert.equal(typeof cached,'function');
 assert.equal(compact(eta.render('main',{tree:{label:'Other'}})),'<main>Other</main>');
 assert.equal(eta.templatesSync.get(eta.resolvePath('main')),cached);
 console.log('BASELINE_RECURSION_LAYOUT_CACHE Root[A[A1]][B]');
});
test('parallel async include uses real renderAsync path and controlled release',async()=>{
 const eta=new Eta({views,cache:true,debug:true,autoTrim:false});
 let left,right;
 const gates={left:new Promise(r=>left=r),right:new Promise(r=>right=r)};
 let completed=false;
 const pending=eta.renderAsync('parallel',{gates}).then(s=>{completed=true;return s;});
 right();await Promise.resolve();assert.equal(completed,false);
 left();assert.equal(compact(await pending),'left|right');
 assert.equal(typeof eta.templatesAsync.get(eta.resolvePath('parallel')),'function');
 console.log('BASELINE_ASYNC_BRANCHES left|right');
});
test('runtime error chain retains original error and subsequent render works',()=>{
 const eta=new Eta({views,debug:true,cache:true,autoTrim:false});
 const problem=new RangeError('leaf failure');
 let caught;
 try{eta.render('failing',{problem});}catch(e){caught=e;}
 assert.ok(caught);assert.match(caught.message,/leaf failure/);
 assert.match(caught.message,/parts[\\/]fail\.eta:2/);
 let original=caught;while(original.cause)original=original.cause;
 assert.equal(original,problem);
 assert.equal(eta.renderString('<%= it.value %>',{value:'<ok>'}),'&lt;ok&gt;');
 console.log('BASELINE_CAUSE_AND_RECOVERY RangeError');
});
