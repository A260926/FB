import test from 'node:test';
import assert from 'node:assert/strict';
import { h } from 'preact';
import { renderToString, renderToStringAsync } from '../src/index.js';
import { renderFixture, parseAndApply } from './fixture.mjs';
test('ordinary SSR escapes text and preserves label linkage',()=>{
 assert.equal(renderToString(h('label',{htmlFor:'x'},'A&B')), '<label for="x">A&amp;B</label>');
 console.log('NORMAL escaped label linkage OK');
});
test('async entry preserves non-suspending structure',async()=>{
 assert.equal(await renderToStringAsync(h('main',null,[h('b',null,'one'),h('i',null,'two')])), '<main><b>one</b><i>two</i></main>');
 console.log('NORMAL async ordered siblings OK');
});
test('streamed span attaches to matching comment range',async()=>{
 const {shell,html}=await renderFixture('span');assert.match(shell,/waiting/);
 const {dom,document,errors}=await parseAndApply(html);
 assert.deepEqual(errors,[]);assert.equal(document.querySelector('#host > #loaded')?.textContent,'ready');assert.equal(document.querySelector('#fallback'),null);dom.window.close();
 console.log('NORMAL streamed span DOM attachment OK');
});
