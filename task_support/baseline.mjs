import assert from 'node:assert/strict';import {world,settle,select} from './world.mjs';import {mountEditor} from '../src/app.mjs';
export async function baseline(){const w=world();try{
 const app=mountEditor(w.host,'<div>one <b>two</b></div><div>three</div>');app.content.focus();
 const first=app.content.firstChild;select(w.window,first,0,first,first.childNodes.length);
 app.editor.makeUnorderedList();await settle();
 assert.equal(app.editor.getHTML(),'<ul><li>one <b>two</b></li></ul><div>three</div>');
 assert.equal(app.preview.textContent,app.editor.getHTML());console.log('LIST_BASELINE_OK');
 app.undo();await settle();assert.equal(app.editor.getHTML(),'<div>one <b>two</b></div><div>three</div>');console.log('UNDO_BASELINE_OK');
 app.redo();await settle();assert.equal(app.content.querySelectorAll('li').length,1);console.log('REDO_BASELINE_OK');app.dispose();
 }finally{await w.close();}}
