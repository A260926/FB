import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ol><li>top caret</li></ol>');
const li = h.editable.querySelector('li');
selectTextRange(h, li, 0, 0);
h.pasteExt.cleanPaste('<ol><li>level one<ol><li>level two</li></ol></li></ol>');
console.log(h.editable.innerHTML);
