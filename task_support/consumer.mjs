// Fixed application consumer: exercises the new API independently of submitted tests.
import assert from 'node:assert/strict';import {world,settle,select} from './world.mjs';import {mountEditor} from '../src/app.mjs';
export async function consume(){const w=world();try{
 const app=mountEditor(w.host,'<div>甲</div><div>乙<b>丙</b></div><div>丁</div>');app.content.focus();
 const [a,b,c]=app.content.children, left=b.firstChild,right=b.lastChild.firstChild;
 let clicks=0;b.addEventListener('probe',()=>clicks++);
 select(w.window,right,1,left,0);assert.equal(typeof app.moveBlocks,'function');
 assert.equal(app.moveBlocks('up'),true);await settle();
 assert.deepEqual([...app.content.children].map(n=>n.textContent),['乙丙','甲','丁']);assert.equal(app.content.firstChild,b);
 assert.equal(w.window.getSelection().anchorNode,right);assert.equal(w.window.getSelection().anchorOffset,1);assert.equal(w.window.getSelection().focusNode,left);assert.equal(w.window.getSelection().focusOffset,0);
 b.dispatchEvent(new w.window.Event('probe'));assert.equal(clicks,1);assert.equal(app.preview.textContent,app.editor.getHTML());
 app.undo();await settle();assert.deepEqual([...app.content.children].map(n=>n.textContent),['甲','乙丙','丁']);
 assert.equal(w.window.getSelection().anchorNode.textContent,'丙');assert.equal(w.window.getSelection().focusNode.textContent,'乙');
 app.redo();await settle();assert.deepEqual([...app.content.children].map(n=>n.textContent),['乙丙','甲','丁']);
 const html=app.editor.getHTML();assert.equal(app.moveBlocks('up'),false);assert.equal(app.editor.getHTML(),html);
 app.undo();await settle();assert.equal(app.content.firstChild.textContent,'甲');app.dispose();console.log('MOVE_CONSUMER_OK');
 }finally{await w.close();}}
