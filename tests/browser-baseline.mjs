import assert from 'node:assert/strict';
import {mkdirSync,writeFileSync} from 'node:fs';
import {withPage} from '../task_support/browser.mjs';
const result=await withPage(async page=>{
  assert.equal(await page.evaluate(()=>document.querySelector('#base [data-tag]').dataset.tag),'release');
  await page.evaluate(()=>window.desk.view.focus());
  await page.send('Input.insertText',{text:'浏览器'});
  const typed=await page.evaluate(()=>({text:window.desk.view.state.doc.textContent,dom:document.querySelector('.ProseMirror').textContent,
    revision:window.desk.store.snapshot().revision,pending:document.querySelectorAll('#changes li').length,
    focus:document.activeElement.classList.contains('ProseMirror')}));
  assert.ok(typed.text.startsWith('浏览器'));assert.equal(typed.text,typed.dom);assert.equal(typed.revision,1);assert.equal(typed.pending,1);assert.equal(typed.focus,true);
  await page.evaluate(()=>document.querySelector('#wrap').click());
  assert.equal(await page.evaluate(()=>document.querySelectorAll('.ProseMirror > blockquote').length),1);
  assert.equal(await page.evaluate(()=>document.querySelector('.ProseMirror strong').textContent),'保留结构与格式');
  return {typed:true,focus:true,blockquote:true,tag:true,revision:await page.evaluate(()=>window.desk.store.snapshot().revision)};
});
mkdirSync('reports',{recursive:true});writeFileSync('reports/browser-baseline.json',JSON.stringify(result,null,2));
console.log('browser typed=true focus=true blockquote=true tag=true');
