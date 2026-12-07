'use strict';
const test=require('node:test');const assert=require('node:assert/strict');
const {installDOM}=require('./dom.cjs');const {draws}=installDOM();
const Editor=require('../lib/CanvasTextEditor');const Document=require('../lib/Document');
test('production editor normal selection, proxy input, document splice and render',()=>{
 const doc=new Document('abc\ndef');const editor=new Editor(doc,{width:80,height:48});
 const s=editor.getSelection();s.setPosition(1,0);s.setPosition(2,1,true);
 assert.equal(editor.inputEl.value,'bc\nde#');
 editor.insertTextAtCurrentPosition('X');assert.equal(doc.storage.join(''),'aXf');
 assert.deepEqual(s.getPosition(),[2,0]);
 editor.inputEl.value='Z#';editor.inputEl.dispatch('input');
 assert.equal(doc.storage.join(''),'aXZf');
 assert.ok(draws.some(x=>x.kind==='text'&&x.args[0]==='aXZf'));
 console.log('NORMAL editor constructor/selection/proxy input/render PASS');
});
test('existing coordinate model is character based and clamps virtual columns',()=>{
 const doc=new Document('a\tb\nq');const editor=new Editor(doc);const s=editor.getSelection();
 s.setPosition(1,0);s.setPosition(1,1,true);
 assert.equal(editor.inputEl.value,'\tb\nq#');
 s.setPosition(20,1);assert.deepEqual(s.getPosition(),[1,1]);
 console.log('OBSERVED linear copy includes tab and newline; column20 clamps to1');
 console.log('GAP softWrap API',typeof editor.setSoftWrap,'visual position',typeof s.getVisualPosition);
 const before=draws.length;new Editor(new Document('abcdefgh'),{width:32,height:48});
 assert.ok(draws.slice(before).some(x=>x.kind==='text'&&x.args[0]==='abcdefgh'));
 console.log('OBSERVED width4 renders one unwrapped logical line abcdefgh');
});
