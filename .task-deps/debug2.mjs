import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ul><li>Before <i>after</i></li><li>Sibling</li></ul>');
const li = h.editable.querySelector('li');
const r = selectTextRange(h, li, 7, 7);
console.log('range collapsed:', r.collapsed, 'start:', r.startContainer.nodeName, r.startContainer.nodeValue, r.startOffset);
h.pasteExt.cleanPaste('<p>X</p><ul><li>nested</li></ul>');
console.log(h.editable.innerHTML);
