import { createHarness, selectTextRange } from './harness.mjs';

function dump(label, html) {
    console.log('== ' + label);
    console.log(html);
}

// cross two li
{
    const h = createHarness('<ol><li>One two</li><li>Three four</li><li>Five</li></ol>');
    const items0 = h.editable.querySelectorAll('li');
    const r = h.doc.createRange();
    r.setStart(items0[0].firstChild, 4);
    r.setEnd(items0[1].firstChild, 5);
    h.doc.getSelection().removeAllRanges();
    h.doc.getSelection().addRange(r);
    h.pasteExt.cleanPaste('<p>Mid</p><ol><li>ordered nested</li></ol>');
    dump('cross two li', h.editable.innerHTML);
    const sel = h.doc.getSelection();
    console.log('caret:', sel.anchorNode && sel.anchorNode.nodeValue, sel.anchorOffset, 'collapsed', sel.isCollapsed);
}

// whole li selection
{
    const h = createHarness('<ul><li>whole text</li><li>keep me</li></ul>');
    const li = h.editable.querySelector('li');
    const r = h.doc.createRange();
    r.selectNodeContents(li);
    h.doc.getSelection().removeAllRanges();
    h.doc.getSelection().addRange(r);
    h.pasteExt.cleanPaste('<p>Fresh</p>');
    dump('whole li selection', h.editable.innerHTML);
}

// paragraph context (non-list)
{
    const h = createHarness('<p>Alpha beta gamma</p>');
    const p = h.editable.querySelector('p');
    selectTextRange(h, p, 6, 10);
    h.pasteExt.cleanPaste('<p>one</p><ul><li>two</li></ul>');
    dump('paragraph context', h.editable.innerHTML);
}

// cleanAttrs strips style/class
{
    const h = createHarness('<ul><li>x</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 0, 0);
    h.pasteExt.cleanPaste('<p class="c" style="color:red" data-x="1"><b style="font-weight:700">styled</b></p>');
    dump('cleanAttrs', h.editable.innerHTML);
}

// custom preCleanReplacements still honored
{
    const h = createHarness('<ul><li>x</li></ul>');
    h.pasteExt.preCleanReplacements = [[/CUSTOM_TOKEN/g, 'replaced-token']];
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 1, 1);
    h.pasteExt.cleanPaste('<p>CUSTOM_TOKEN</p>');
    dump('preCleanReplacements', h.editable.innerHTML);
}

// start li with a nested list, caret before nested list
{
    const h = createHarness('<ul><li>top text<ul><li>child</li></ul></li><li>sib</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 4, 4);
    h.pasteExt.cleanPaste('<p>PASTED</p>');
    dump('nested list in start li', h.editable.innerHTML);
}
