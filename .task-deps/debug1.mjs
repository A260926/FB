import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ul><li>Alpha <b>beta</b> gamma</li><li>Second item</li><li>Third item</li></ul>');
const li = h.editable.querySelector('li');
selectTextRange(h, li, 6, 10);
h.pasteExt.cleanPaste(
  '<p>Intro paragraph</p>' +
  '<ul><li>outer one<ul><li>inner one</li><li>inner two</li></ul></li>' +
  '<li>outer two</li></ul>' +
  '<p>Closing paragraph</p>'
);
console.log(h.editable.innerHTML);
console.log('--- selection:', h.doc.getSelection().anchorNode && h.doc.getSelection().anchorNode.textContent, h.doc.getSelection().anchorOffset);
