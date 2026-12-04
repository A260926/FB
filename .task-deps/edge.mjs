import { createHarness, selectTextRange } from './harness.mjs';
let failures = 0;
const check = (c, m) => { if (!c) { failures++; console.error('FAIL:', m); } else console.log('ok  :', m); };

// baseline-equivalent
{
    const h = createHarness('<p>Alpha <strong>bold</strong></p>');
    check(h.editor.elements.length === 1, 'baseline editor ready');
    check(Object.values(h.editor.serialize())[0].value.includes('<strong>bold</strong>'), 'baseline serialized inline');
    h.editor.setContent('<p>Changed</p>');
    check(h.editor.getContent().includes('Changed'), 'baseline setContent');
    check(h.editable.getAttribute('contenteditable') === 'true', 'baseline editable attr');
}

// default paste options (forcePlainText) plain text into paragraph
{
    const h = createHarness('<p>Hello world</p>');
    const p = h.editable.querySelector('p');
    selectTextRange(h, p, 6, 11);
    h.pasteExt.doPaste(undefined, 'there', h.editable);
    check(h.editable.textContent === 'Hello there', 'default plain paste in paragraph: ' + h.editable.textContent);
    check(!h.editable.querySelector('p p'), 'no nested paragraphs');
}

// full list selection (selectNodeContents on the ul)
{
    const h = createHarness('<ul><li>one</li><li>two</li></ul>');
    const ul = h.editable.querySelector('ul');
    const r = h.doc.createRange();
    r.selectNodeContents(ul);
    h.doc.getSelection().removeAllRanges();
    h.doc.getSelection().addRange(r);
    h.pasteExt.cleanPaste('<p>replaced</p>');
    check(!h.editable.textContent.includes('one') && !h.editable.textContent.includes('two'), 'full list selection replaced all items');
    check(h.editable.textContent.includes('replaced'), 'full list paste content present');
    check(!h.editable.querySelector('ul p, ol p'), 'full list result legal');
}

// heading context keeps heading semantics on first block
{
    const h = createHarness('<h2>Heading text here</h2>');
    const h2 = h.editable.querySelector('h2');
    selectTextRange(h, h2, 8, 12);
    h.pasteExt.cleanPaste('<p>first</p><p>second</p>');
    check(h.editable.querySelector('h2') !== null, 'heading block retained');
    check(h.editable.textContent.includes('Heading') && h.editable.textContent.includes('here'), 'heading surrounding text kept');
    check(h.editable.textContent.includes('first') && h.editable.textContent.includes('second'), 'both pasted paragraphs present');
    check(!h.editable.querySelector('h2 h2, h2 p'), 'no illegal nesting in heading path');
}

// nested list inside the start li, caret in its lead text
{
    const h = createHarness('<ul><li>top text<ul><li>child</li></ul></li><li>sib</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 4, 4);
    h.pasteExt.cleanPaste('<p>PASTED</p>');
    check(h.editable.textContent.includes('child') && h.editable.textContent.includes('sib'), 'nested child and sibling retained');
    const nested = h.editable.querySelector('ul ul');
    check(!!nested && nested.children[0].textContent === 'child', 'nested list still attached to an li');
    check(!h.editable.querySelector('ul p, ol p'), 'no paragraph inside list');
}

// bold link with targetBlank
{
    const h = createHarness('<ul><li>x</li></ul>');
    h.editor.options.targetBlank = true;
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 1, 1);
    h.pasteExt.cleanPaste('<p><a href="https://e.test">e</a></p>');
    const a = h.editable.querySelector('a');
    check(!!a && a.getAttribute('target') === '_blank', 'targetBlank applied to pasted anchor');
    check(a.getAttribute('rel') === 'noopener noreferrer', 'rel set on target blank anchor');
}

// cleanTags removes meta, unwrapTags honored
{
    const h = createHarness('<ul><li>x</li></ul>');
    h.pasteExt.unwrapTags = ['sub'];
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 1, 1);
    h.pasteExt.cleanPaste('<p>a<sub>sub</sub>b<meta name="x"></p>');
    check(!h.editable.querySelector('meta'), 'meta tag removed by cleanTags');
    check(!h.editable.querySelector('sub'), 'sub unwrapped via unwrapTags');
    check(h.editable.textContent.includes('asubb') || h.editable.textContent.replace(/\s/g,'').includes('asubb'), 'unwrapped text retained');
}

if (failures) { console.error(failures + ' FAILURES'); process.exit(1); }
console.log('EDGE CASES PASSED');
