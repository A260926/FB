import {createEditor,pasteHTML,tick} from '../task_support/editor.js';
export async function run(check){
 const fixture=await(await fetch('/fixtures/nested.html')).text();
 const app=await createEditor();let pastes=0,changes=0;
 app.element.addEventListener('trix-paste',()=>pastes++);app.element.addEventListener('trix-change',()=>changes++);
 await pasteHTML(app.element,fixture);
 const doc=app.editor.getDocument(),blocks=doc.getBlocks();
 check(doc.toString().includes('Outer bold')&&doc.toString().includes('Inner')&&doc.toString().includes('Tail'),'real clipboard insertion reaches production Document');
 check(blocks.some(b=>b.getAttributes().join('/')==='bulletList/bullet/numberList/number'),'nested ordered scope maps through parser into block attributes');
 check(app.element.querySelector('ul li ol li')?.textContent==='Inner','production DocumentView renders nested list');
 check(app.element.querySelector('strong')?.textContent==='bold','inline marks survive import and render');
 check(pastes===1&&changes>=1,'real input controller emits paste/change');
 check(app.input.value.includes('<ol>'),'editor serializes rendered list to its linked input');
 const serialized=JSON.parse(JSON.stringify(app.editor));
 app.editor.undo();await tick();check(!app.editor.getDocument().toString().includes('Inner'),'paste undo restores previous document');
 app.editor.redo();await tick();check(app.editor.getDocument().toString().includes('Inner'),'paste redo restores content');
 app.editor.loadJSON(serialized);await tick();check(app.element.querySelector('ul li ol li')?.textContent==='Inner','JSON roundtrip restores rendered nested list');
 app.close();
 const numbered=await createEditor();await pasteHTML(numbered.element,await(await fetch('/fixtures/numbered.html')).text());
 check(numbered.editor.getDocument().toString().includes('Independent'),'numbering fixture reaches real paste route');
 check(numbered.element.querySelector('ol ol li')?.textContent==='Nested one','numbering fixture retains nested DOM before enhancement');
 const observed={rootLists:numbered.element.querySelectorAll(':scope > ol').length,starts:[...numbered.element.querySelectorAll('ol')].map(n=>n.getAttribute('start')),values:[...numbered.element.querySelectorAll('li')].map(n=>n.getAttribute('value'))};
 numbered.close();return 'TRIX_BASELINE_PASTE_MODEL_DOM_HISTORY_JSON_OK\nNUMBERING_OBSERVATION='+JSON.stringify(observed);
}
