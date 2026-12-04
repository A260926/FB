import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ul><li>q caret</li></ul>');
selectTextRange(h, h.editable.querySelector('li'), 2, 2);
h.pasteExt.cleanPaste('<blockquote>quote</blockquote><pre>code</pre>');
console.log(h.editable.innerHTML);
