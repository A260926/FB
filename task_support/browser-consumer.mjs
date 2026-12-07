import assert from 'node:assert/strict';
import {withPage} from './browser.mjs';
await withPage(async page=>{
  await page.evaluate(()=>document.querySelector('#insert').click());
  const before=await page.evaluate(()=>({base:window.desk.store.snapshot().baseDoc.toJSON(),working:window.desk.store.snapshot().doc.toJSON(),
    selection:window.desk.view.state.selection.toJSON()}));
  assert.equal(await page.evaluate(()=>document.querySelectorAll('#changes input[type=checkbox]').length),1);
  await page.evaluate(()=>{document.querySelector('#changes input[type=checkbox]').click();document.querySelector('#accept-selected').click();});
  assert.deepEqual(await page.evaluate(()=>window.desk.store.snapshot().baseDoc.toJSON()),before.working);
  assert.deepEqual(await page.evaluate(()=>window.desk.view.state.selection.toJSON()),before.selection);
  assert.equal(await page.evaluate(()=>window.desk.store.snapshot().changes.changes.length),0);
  await page.evaluate(()=>document.querySelector('#delete').click());
  await page.evaluate(()=>{document.querySelector('#changes input[type=checkbox]').click();document.querySelector('#reject-selected').click();});
  assert.deepEqual(await page.evaluate(()=>window.desk.view.state.doc.toJSON()),before.working);
  assert.deepEqual(await page.evaluate(()=>window.desk.store.snapshot().doc.toJSON()),before.working);
  assert.equal(await page.evaluate(()=>window.desk.store.snapshot().changes.changes.length),0);
  await page.evaluate(()=>window.desk.view.focus());
  await page.send('Input.insertText',{text:'继续'});
  assert.equal(await page.evaluate(()=>window.desk.store.snapshot().changes.changes.length),1);
  assert.equal(await page.evaluate(()=>window.desk.view.state.doc.textContent.includes('继续')),true);
  assert.equal(await page.evaluate(()=>window.desk.view.state.doc.eq(window.desk.store.snapshot().doc)),true);
});
console.log('browser consumer accepted=true rejected=true continued=true');
