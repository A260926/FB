import assert from 'node:assert/strict';import {world,input} from './world.mjs';import {mountComposer} from '../src/app.mjs';
export async function baseline(){const w=world();try{
 const app=mountComposer(w.host,{html:'<div>你好</div>'});app.content.focus();
 app.content.firstChild.firstChild.data='你好世界';input(w.window,app.content,{data:'世界'});
 assert.equal(app.preview.textContent,'<div>你好世界</div>');assert.equal(app.content.contentEditable,'true');console.log('PELL_INPUT_OK');
 const people=await app.lookup('li');assert.deepEqual(people.map(p=>p.id),['li','lin']);assert.deepEqual([...app.results.children].map(n=>n.textContent),['李明','林岚']);console.log('DIRECTORY_LOOKUP_OK');
 app.dispose();assert.equal(w.host.children.length,0);console.log('DISPOSE_BASELINE_OK');
}finally{await w.close();}}
