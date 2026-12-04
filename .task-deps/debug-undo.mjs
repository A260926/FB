// Reuse the shim environment but debug the undo/selection flow directly.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { JSDOM } from '../.task-deps/node_modules/jsdom/lib/api.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..');
const bundle = fs.readFileSync(path.join(repo, 'dist/js/medium-editor.js'), 'utf8');

const dom = new JSDOM('<!doctype html><html><body></body></html>', {
    pretendToBeVisual: true, runScripts: 'outside-only'
});
const { window } = dom;
const doc = window.document;
const undoStack = [];
doc.queryCommandSupported = () => false;
doc.execCommand = function (command, ui, value) {
    if (command === 'insertHTML') {
        const sel = doc.getSelection();
        const range = sel.getRangeAt(0);
        const active = doc.activeElement;
        undoStack.push({ editable: active, html: active.innerHTML,
            selection: window.MediumEditor.selection.exportSelection(active, doc) });
        range.deleteContents();
        const holder = doc.createElement('div');
        holder.innerHTML = value;
        const frag = doc.createDocumentFragment();
        let lastNode = null;
        while (holder.firstChild) lastNode = frag.appendChild(holder.firstChild);
        range.insertNode(frag);
        if (lastNode) {
            const next = doc.createRange();
            next.setStartAfter(lastNode); next.collapse(true);
            sel.removeAllRanges(); sel.addRange(next);
        }
        return true;
    }
    if (command === 'undo') {
        const entry = undoStack.pop();
        entry.editable.innerHTML = entry.html;
        entry.editable.dispatchEvent(new window.InputEvent('input', { bubbles: true, inputType: 'historyUndo' }));
        return true;
    }
    return false;
};
window.eval(bundle);
globalThis.NodeFilter = window.NodeFilter;
globalThis.MediumEditor = window.MediumEditor;

const host = doc.createElement('div');
host.setAttribute('contenteditable', 'true');
host.innerHTML = '<ul><li>Undo <b>middle</b> tail</li><li>Keep sibling</li></ul>';
doc.body.appendChild(host);
host.focus();
const editor = new window.MediumEditor(host, { toolbar: false, placeholder: false,
    paste: { forcePlainText: true, cleanPastedHTML: true } });
const paste = editor.getExtensionByName('paste');

const li = host.querySelector('li');
const walker = doc.createTreeWalker(li, NodeFilter.SHOW_TEXT, null, false);
let node, cur = 0, sp, ep;
while ((node = walker.nextNode())) {
    const nx = cur + node.nodeValue.length;
    if (!sp && 5 <= nx) sp = { node, offset: 5 - cur };
    if (11 <= nx) { ep = { node, offset: 11 - cur }; break; }
    cur = nx;
}
const r = doc.createRange();
r.setStart(sp.node, sp.offset); r.setEnd(ep.node, ep.offset);
const sel = doc.getSelection();
sel.removeAllRanges(); sel.addRange(r);
console.log('selected:', r.toString());
const before = window.MediumEditor.selection.exportSelection(host, doc);
console.log('selectionBefore:', JSON.stringify(before));
console.log('pendingUndo before paste:', paste.pendingUndo);

paste.cleanPaste('<p>Pasted block</p><ul><li>pasted nested</li></ul>');
console.log('pendingUndo after paste:', JSON.stringify({ has: !!paste.pendingUndo, sameEditable: paste.pendingUndo && paste.pendingUndo.editable === host }));
console.log('selectionBefore stored:', JSON.stringify(paste.pendingUndo && paste.pendingUndo.selectionBefore));

host.addEventListener('input', e => console.log('[input event] inputType=', e.inputType, 'defaultPrevented? no'));
doc.execCommand('undo');
console.log('pendingUndo after undo:', paste.pendingUndo);
const after = window.MediumEditor.selection.exportSelection(host, doc);
console.log('selectionAfterUndo:', JSON.stringify(after));
console.log('content matches:', host.innerHTML === '<ul><li>Undo <b>middle</b> tail</li><li>Keep sibling</li></ul>');
console.log('live selection anchor:', sel.anchorNode && sel.anchorNode.nodeValue, sel.anchorOffset, 'focus:', sel.focusNode && sel.focusNode.nodeValue, sel.focusOffset);
