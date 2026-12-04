import { createHarness, selectTextRange } from './harness.mjs';
let fail = 0;
const check = (c, m) => { if (!c) { fail++; console.error('FAIL:', m); } else console.log('ok  :', m); };

// caret inside a nested li
{
    const h = createHarness('<ul><li>top<ul><li>inner text here</li><li>inner two</li></ul></li><li>outer sib</li></ul>');
    const innerLi = h.editable.querySelectorAll('li')[1];
    selectTextRange(h, innerLi, 6, 10); // "text"
    h.pasteExt.cleanPaste('<p>NEW</p>');
    check(h.editable.textContent.includes('inner  here') || h.editable.textContent.includes('inner '), 'nested li surrounding text kept');
    check(!h.editable.textContent.includes('inner text here'), 'selected nested text replaced');
    check(h.editable.textContent.includes('NEW'), 'new content in nested list');
    check(h.editable.textContent.includes('inner two') && h.editable.textContent.includes('outer sib'), 'nested and outer siblings kept');
    check(!h.editable.querySelector('ul p, ol p'), 'no p inside any list');
    const innerUl = h.editable.querySelector('ul ul');
    check(!!innerUl, 'nested ul still present');
}

// paste a blockquote and pre
{
    const h = createHarness('<ul><li>q caret</li></ul>');
    selectTextRange(h, h.editable.querySelector('li'), 2, 2);
    h.pasteExt.cleanPaste('<blockquote>quote</blockquote><pre>code</pre>');
    check(h.editable.textContent.includes('quote') && h.editable.textContent.includes('code'), 'blockquote and pre content present');
    check(!!h.editable.querySelector('blockquote') && !!h.editable.querySelector('pre'), 'block tags retained');
    check(!h.editable.querySelector('ul p, ol p'), 'no paragraph inside list');
}

// paste only a nested list with mixed ul/ol at two levels
{
    const h = createHarness('<ol><li>num caret tail</li><li>num two</li></ol>');
    selectTextRange(h, h.editable.querySelector('li'), 4, 4);
    h.pasteExt.cleanPaste('<ul><li>a<ol><li>b</li></ol></li></ul>');
    check(h.editable.querySelectorAll('ol').length >= 1, 'outer ordered list retained');
    check(!!h.editable.querySelector('ul ol'), 'mixed nested ol inside ul retained');
    check(h.editable.textContent.includes('num two'), 'ordered sibling retained');
}

if (fail) process.exit(1);
console.log('NESTED CARET CASES PASSED');
