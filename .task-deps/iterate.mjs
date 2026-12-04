// Iteration harness for the structured paste algorithm (run under jsdom).
import { createHarness, selectTextRange, caretTextOffset } from './harness.mjs';

let failures = 0;
function check(cond, msg) {
    if (!cond) {
        failures += 1;
        console.error('FAIL:', msg);
    } else {
        console.log('ok  :', msg);
    }
}

function count(editable, selector) {
    return editable.querySelectorAll(selector).length;
}

// Case 1: full-featured HTML paste over a partial selection in one li (forward range).
{
    const h = createHarness(
        '<ul><li>Alpha <b>beta</b> gamma</li><li>Second item</li><li>Third item</li></ul>'
    );
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 6, 10); // selects "beta"

    let inputCount = 0;
    h.editor.subscribe('editableInput', () => { inputCount += 1; });

    h.pasteExt.cleanPaste(
        '<p>Intro paragraph</p>' +
        '<ul><li>outer one<ul><li>inner one</li><li>inner two</li></ul></li>' +
        '<li>outer two</li></ul>' +
        '<p>Closing paragraph</p>'
    );

    const html = h.editable.innerHTML;
    const topList = h.editable.firstChild;
    check(topList.children.length === 5, 'case1 five top-level li got ' + topList.children.length);
    check(!h.editable.querySelector('p ul') && !h.editable.querySelector('p ol'), 'case1 no list inside paragraph');
    check(!h.editable.querySelector('ul p') && !h.editable.querySelector('ol p'), 'case1 no paragraph directly inside list');
    check(/Alpha /.test(h.editable.textContent), 'case1 before-selection text kept');
    check(/ gamma/.test(h.editable.textContent), 'case1 after-selection text kept');
    check(!/beta/.test(h.editable.textContent), 'case1 selected text replaced');
    check(h.editable.textContent.includes('Intro paragraph'), 'case1 intro paragraph present');
    check(h.editable.textContent.includes('Closing paragraph'), 'case1 closing paragraph present');
    const outerNested = topList.querySelector('li > ul');
    check(!!outerNested && outerNested.children.length === 2, 'case1 nested list kept inside owning li with 2 items');
    const innerNested = outerNested.querySelector('li > ul');
    check(!!innerNested && innerNested.children[0].textContent === 'inner one', 'case1 second nesting level preserved');
    check(h.editable.textContent.includes('Second item') && h.editable.textContent.includes('Third item'),
        'case1 unselected sibling items preserved');
    check(topList.children[topList.children.length - 1].textContent === 'Third item', 'case1 last sibling still final item');
    check(inputCount === 1, 'case1 exactly one editableInput (' + inputCount + ')');

    const sel = h.doc.getSelection();
    check(sel.isCollapsed, 'case1 caret collapsed');
    check(sel.anchorNode.nodeValue === 'Closing paragraph' && sel.anchorOffset === 'Closing paragraph'.length,
        'case1 caret at logical end of pasted content');
}

// Case 2: collapsed caret keeps both sides of the li; nested list attaches to first li.
{
    const h = createHarness('<ul><li>Before <i>after</i></li><li>Sibling</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 7, 7); // caret between "Before " and "after"

    h.pasteExt.cleanPaste('<p>X</p><ul><li>nested</li></ul>');

    const topList2 = h.editable.firstChild;
    check(topList2.children.length === 3, 'case2 three top-level li got ' + topList2.children.length);
    check(topList2.children[0].textContent.startsWith('Before X'), 'case2 lead li keeps before text and paragraph');
    check(topList2.children[0].querySelector('ul > li') && topList2.children[0].querySelector('ul > li').textContent === 'nested',
        'case2 nested list inside lead li');
    check(topList2.children[1].textContent === 'after', 'case2 after-caret text in its own li');
    check(topList2.children[2].textContent === 'Sibling', 'case2 sibling untouched');
}

// Case 3: a backward selection (anchor after focus) is handled by the same forward span.
{
    const h = createHarness('<ul><li>Alpha <b>beta</b> gamma</li><li>Second</li></ul>');
    const li = h.editable.querySelector('li');
    const r = selectTextRange(h, li, 6, 10);

    const forwardSpan = h.pasteExt.describeListSpan(r);

    // Build a genuine backward selection (anchor after focus).
    const sel = h.doc.getSelection();
    sel.setBaseAndExtent(r.endContainer, r.endOffset, r.startContainer, r.startOffset);
    check(sel.anchorNode === r.endContainer, 'case3 backward selection anchor is the later point');
    const liveRange = sel.getRangeAt(0);
    const backwardSpan = h.pasteExt.describeListSpan(liveRange);

    check(backwardSpan.startOffset === forwardSpan.startOffset &&
          backwardSpan.endOffset === forwardSpan.endOffset,
        'case3 backward selection normalizes to the same forward span');
    check(backwardSpan.startLi === forwardSpan.startLi && backwardSpan.endLi === forwardSpan.endLi,
        'case3 backward selection keeps the same list items');

    h.pasteExt.cleanPaste('<p>Replaced</p>');
    check(!/beta/.test(h.editable.textContent), 'case3 selected text replaced');
    check(h.editable.textContent.includes('Alpha ') && h.editable.textContent.includes(' gamma'),
        'case3 keeps surrounding text');
    check(h.editable.textContent.includes('Second'), 'case3 keeps sibling');
}

// Case 4: selection spanning two li of an ordered list; numbering siblings preserved.
{
    const h = createHarness('<ol><li>One two</li><li>Three four</li><li>Five</li></ol>');
    const items0 = h.editable.querySelectorAll('li');
    const r = h.doc.createRange();
    r.setStart(items0[0].firstChild, 4);       // inside "two"
    r.setEnd(items0[1].firstChild, 5);         // inside "four"
    h.doc.getSelection().removeAllRanges();
    h.doc.getSelection().addRange(r);

    h.pasteExt.cleanPaste('<p>Mid</p><ol><li>ordered nested</li></ol>');

    const topOl = h.editable.firstChild;
    check(topOl.children.length >= 3, 'case4 replacement plus surviving sibling present, got ' + topOl.children.length);
    check(topOl.children[topOl.children.length - 1].textContent === 'Five', 'case4 unselected third item preserved at end');
    check(h.editable.textContent.includes('One '), 'case4 partial before-text retained');
    check(h.editable.querySelector('ol ol > li') !== null, 'case4 nested ordered list retained');
    check(!h.editable.querySelector('ol p'), 'case4 no paragraph inside ordered list');
}

// Case 5: empty li in pasted list is preserved.
{
    const h = createHarness('<ul><li>caret here</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 0, 0);
    h.pasteExt.cleanPaste('<ul><li></li><li>kept</li></ul>');
    const nested = h.editable.querySelector('ul:first-child > li ul, ul:first-child > li');
    const emptyLi = Array.from(h.editable.querySelectorAll('li')).find(el => el.textContent === '' && !el.querySelector('ul,ol'));
    check(!!emptyLi, 'case5 empty li preserved');
    check(h.editable.textContent.includes('kept'), 'case5 non-empty li present');
}

// Case 6: bold anchor inside a pasted list keeps the link and inline styling.
{
    const h = createHarness('<ul><li>anchor caret</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 0, 0);
    h.pasteExt.cleanPaste('<ul><li><b><a href="https://example.test/path">link text</a></b></li></ul>');
    const a = h.editable.querySelector('a');
    check(!!a && a.getAttribute('href') === 'https://example.test/path', 'case6 anchor href preserved');
    check(!!a.closest('b') || !!a.querySelector('b') || a.parentNode.nodeName.toLowerCase() === 'b',
        'case6 bold wrapper preserved around anchor');
    check(a.textContent === 'link text', 'case6 anchor text present');
}

// Case 7: ordered lists at two nesting levels keep their structure.
{
    const h = createHarness('<ol><li>top caret</li></ol>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 0, 0);
    h.pasteExt.cleanPaste('<ol><li>level one<ol><li>level two</li></ol></li></ol>');
    const allOl = h.editable.querySelectorAll('ol');
    check(allOl.length === 3, 'case7 three ordered-list levels got ' + allOl.length);
    const deepest = allOl[allOl.length - 1];
    check(deepest.children[0].textContent === 'level two', 'case7 inner ordered list inside owning li');
    check(!h.editable.querySelector('p'), 'case7 no paragraph wrappers leaked');
    check(h.editable.firstChild.children.length === 2, 'case7 pasted li plus original li both present');
}

// Case 8: plain text paste, single line and multi line.
{
    const h = createHarness('<ul><li>plain caret tail</li><li>sibling</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 6, 6);
    h.pasteExt.doPaste(undefined, 'inline text', h.editable);
    check(h.editable.textContent.includes('inline text'), 'case8a single-line plain text inserted');
    check(!h.editable.querySelector('p'), 'case8a no paragraph for single line text');

    const h2 = createHarness('<ul><li>multi caret</li><li>sibling</li></ul>');
    const li2 = h2.editable.querySelector('li');
    selectTextRange(h2, li2, 6, 6);
    h2.pasteExt.doPaste(undefined, 'line one\nline two', h2.editable);
    check(h2.editable.textContent.includes('line one') && h2.editable.textContent.includes('line two'),
        'case8b multi-line plain text split across blocks');
    check(!h2.editable.querySelector('ul p, ol p'), 'case8b no paragraph inside list');
    check(h2.editable.textContent.includes('sibling'), 'case8b sibling preserved');
}

// Case 9: paragraph wrapping a list is flattened into legal structure.
{
    const h = createHarness('<ul><li>wrap caret</li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 0, 0);
    h.pasteExt.cleanPaste('<p>lead<ul><li>inside</li></ul>tail</p>');
    check(!h.editable.querySelector('p ul, p ol'), 'case9 no list nested inside paragraph');
    check(h.editable.textContent.includes('lead') && h.editable.textContent.includes('inside') &&
        h.editable.textContent.includes('tail'), 'case9 all content retained after flattening');
}

// Case 10: selection before/after inline styling is preserved within the split li.
{
    const h = createHarness('<ul><li><i>keep start</i> middle <b>keep end</b></li></ul>');
    const li = h.editable.querySelector('li');
    selectTextRange(h, li, 11, 17); // selects "middle"
    h.pasteExt.cleanPaste('<p>NEW</p>');
    check(!!h.editable.querySelector('i') && h.editable.querySelector('i').textContent === 'keep start',
        'case10 leading inline style kept');
    check(!!h.editable.querySelector('b') && h.editable.querySelector('b').textContent === 'keep end',
        'case10 trailing inline style kept');
    check(!h.editable.textContent.includes('middle'), 'case10 selected middle replaced');
    check(h.editable.textContent.includes('NEW'), 'case10 new content inserted');
}

if (failures) {
    console.error('\n' + failures + ' failure(s)');
    process.exit(1);
}
console.log('\nALL HARNESS CASES PASSED');
