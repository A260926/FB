import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ul><li>a&nbsp;b</li></ul>');
const li = h.editable.querySelector('li');
selectTextRange(h, li, 1, 1);
h.pasteExt.cleanPaste('<p>x&nbsp;y</p>');
console.log('innerHTML:', h.editable.innerHTML);
console.log('contains nbsp char:', h.editable.innerHTML.includes(' ') || h.editable.textContent.includes(' '));
console.log('contains plain "x y":', h.editable.textContent.includes('x y'));
