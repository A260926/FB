import { createHarness, selectTextRange } from './harness.mjs';
const h = createHarness('<ul><li>Alpha <b>beta</b> gamma</li><li>Second</li></ul>');
const li = h.editable.querySelector('li');
const r = selectTextRange(h, li, 6, 10);
const sel = h.doc.getSelection();
console.log('setBaseAndExtent?', typeof sel.setBaseAndExtent);
if (sel.setBaseAndExtent) {
  sel.setBaseAndExtent(r.endContainer, r.endOffset, r.startContainer, r.startOffset);
  console.log('anchor:', sel.anchorNode.nodeValue, sel.anchorOffset, 'focus:', sel.focusNode.nodeValue, sel.focusOffset, 'rangeCount:', sel.rangeCount);
  const gr = sel.getRangeAt(0);
  console.log('range start:', gr.startContainer.nodeValue, gr.startOffset, 'end:', gr.endContainer.nodeValue, gr.endOffset);
  const b = h.pasteExt.describeListSpan(gr);
  console.log('span from backward selection:', b.startOffset, b.endOffset);
}
