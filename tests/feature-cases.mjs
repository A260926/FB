// Feature cases for structured pasting into list items.
// Runs in a real browser through task_support/feature.html and exports a single
// async run(check) entry point. Every assertion goes through the page's check().
export async function run(check) {
    const doc = document;
    const win = window;

    // ---- small DOM/selection helpers -----------------------------------------

    function createEditor(html, extraPasteOptions) {
        const host = doc.createElement('div');
        host.className = 'case-editor';
        host.setAttribute('contenteditable', 'true');
        host.innerHTML = html;
        doc.body.appendChild(host);

        const editor = new MediumEditor(host, {
            toolbar: false,
            placeholder: false,
            paste: Object.assign({
                forcePlainText: true,
                cleanPastedHTML: true,
                cleanAttrs: ['class', 'style', 'dir'],
                cleanTags: ['meta'],
                unwrapTags: []
            }, extraPasteOptions || {})
        });

        // A real paste always targets a focused editable; focusing also makes the
        // browser's native undo stack attribute the edit to this element.
        host.focus();

        return {
            editor,
            editable: host,
            paste: editor.getExtensionByName('paste')
        };
    }

    // Select a character span (li/block own text) using a TreeWalker, then expose
    // the real window selection on the editable.
    function selectText(root, start, end) {
        const walker = doc.createTreeWalker(root, NodeFilter.SHOW_TEXT, null, false);
        let current = 0, node, startPoint = null, endPoint = null;
        while ((node = walker.nextNode())) {
            const next = current + node.nodeValue.length;
            if (startPoint === null && start <= next) {
                startPoint = { node, offset: start - current };
            }
            if (end <= next) {
                endPoint = { node, offset: end - current };
                break;
            }
            current = next;
        }
        const range = doc.createRange();
        range.setStart(startPoint.node, startPoint.offset);
        range.setEnd(endPoint.node, endPoint.offset);
        const sel = win.getSelection();
        sel.removeAllRanges();
        sel.addRange(range);
        return range;
    }

    function selectBackward(root, start, end) {
        const forward = selectText(root, start, end);
        const sel = win.getSelection();
        // anchor at the later point, focus at the earlier point
        sel.setBaseAndExtent(forward.endContainer, forward.endOffset,
            forward.startContainer, forward.startOffset);
        check(sel.anchorNode === forward.endContainer, 'backward selection anchor is the later point');
        return sel.getRangeAt(0);
    }

    function currentSelectionState(editable) {
        return MediumEditor.selection.exportSelection(editable, doc);
    }

    function selectedText() {
        const sel = win.getSelection();
        return sel.rangeCount ? sel.getRangeAt(0).toString() : '';
    }

    function topList(editable) {
        return editable.firstElementChild;
    }

    const NESTED_HTML =
        '<p>Intro paragraph</p>' +
        '<ul><li>outer one<ul><li>inner one</li><li>inner two</li></ul></li>' +
        '<li>outer two</li></ul>' +
        '<p>Closing paragraph</p>';

    // ---- case 1: full structured HTML over a partial selection ---------------
    {
        const ctx = createEditor(
            '<ul><li>Alpha <b>beta</b> gamma</li><li>Second item</li><li>Third item</li></ul>'
        );
        const li = ctx.editable.querySelector('li');
        const range = selectText(li, 6, 10); // "beta"
        check(range.toString() === 'beta', 'case1 initial selection covers beta');

        let inputEvents = 0;
        ctx.editor.subscribe('editableInput', () => { inputEvents += 1; });

        ctx.paste.cleanPaste(NESTED_HTML);

        const list = topList(ctx.editable);
        check(list.nodeName.toLowerCase() === 'ul', 'case1 top-level list preserved');
        check(list.children.length === 5, 'case1 replacement items plus untouched siblings (5), got ' + list.children.length);
        check(!ctx.editable.querySelector('p ul, p ol'), 'case1 no list nested inside a paragraph');
        check(!ctx.editable.querySelector('ul p, ol p'), 'case1 no paragraph placed directly inside a list');
        check(/Alpha /.test(ctx.editable.textContent), 'case1 text before selection kept');
        check(/ gamma/.test(ctx.editable.textContent), 'case1 text after selection kept');
        check(!/beta/.test(ctx.editable.textContent), 'case1 selected text replaced');
        check(ctx.editable.textContent.includes('Intro paragraph'), 'case1 first paragraph content present');
        check(ctx.editable.textContent.includes('Closing paragraph'), 'case1 last paragraph content present');

        const leadLi = list.children[0];
        const outerNested = leadLi.querySelector(':scope > ul');
        check(!!outerNested && outerNested.children.length === 2,
            'case1 nested list stays inside its owning li with two items');
        check(outerNested.children[0].textContent.startsWith('outer one') &&
            outerNested.children[1].textContent === 'outer two',
            'case1 nested item order and content preserved');
        const innerNested = outerNested.querySelector('li > ul');
        check(!!innerNested && innerNested.children[0].textContent === 'inner one' &&
            innerNested.children[1].textContent === 'inner two',
            'case1 second nesting level retained inside the outer nested li');

        check(ctx.editable.textContent.includes('Second item') && ctx.editable.textContent.includes('Third item'),
            'case1 unselected sibling items are not swallowed');
        check(list.children[list.children.length - 1].textContent === 'Third item',
            'case1 unselected sibling remains the final list item');

        check(inputEvents === 1, 'case1 multiple browser inputs collapse into one editableInput, got ' + inputEvents);

        const sel = win.getSelection();
        check(sel.isCollapsed, 'case1 resulting selection is a collapsed caret');
        check(sel.anchorNode.nodeValue === 'Closing paragraph' &&
            sel.anchorOffset === 'Closing paragraph'.length,
            'case1 caret is at the logical end of the inserted content');
    }

    // ---- case 2: collapsed caret keeps both sides, nested list attaches to li
    {
        const ctx = createEditor('<ul><li>Before <i>after</i></li><li>Sibling</li></ul>');
        const li = ctx.editable.querySelector('li');
        selectText(li, 7, 7);
        check(win.getSelection().isCollapsed, 'case2 starts from a collapsed caret');

        ctx.paste.cleanPaste('<p>X</p><ul><li>nested</li></ul>');

        const list = topList(ctx.editable);
        check(list.children.length === 3, 'case2 lead, tail and sibling produce three items, got ' + list.children.length);
        check(list.children[0].textContent.startsWith('Before X'), 'case2 text before caret continues the first li');
        check(!!list.children[0].querySelector('ul > li'), 'case2 pasted list nests inside the first li');
        check(list.children[1].textContent === 'after', 'case2 text after caret moves into its own li');
        check(list.children[2].textContent === 'Sibling', 'case2 unselected sibling untouched');
    }

    // ---- case 3: backward selection follows the same rule --------------------
    {
        const ctx = createEditor('<ul><li>Alpha <b>beta</b> gamma</li><li>Second</li></ul>');
        const li = ctx.editable.querySelector('li');
        const range = selectBackward(li, 6, 10);

        const span = ctx.paste.describeListSpan(range);
        check(span.startOffset === 6 && span.endOffset === 10, 'case3 backward selection normalizes to forward offsets');
        check(span.startLi === span.endLi, 'case3 backward selection stays inside the same li');

        ctx.paste.cleanPaste('<p>Replaced</p>');
        check(!/beta/.test(ctx.editable.textContent), 'case3 backward selection content replaced');
        check(ctx.editable.textContent.includes('Alpha ') && ctx.editable.textContent.includes(' gamma'),
            'case3 surrounding text kept for backward selection');
        check(ctx.editable.textContent.includes('Second'), 'case3 sibling kept for backward selection');
    }

    // ---- case 4: selection across two li of an ordered list ------------------
    {
        const ctx = createEditor('<ol><li>One two</li><li>Three four</li><li>Five</li></ol>');
        const items = ctx.editable.querySelectorAll('li');
        const range = doc.createRange();
        range.setStart(items[0].firstChild, 4);
        range.setEnd(items[1].firstChild, 5);
        win.getSelection().removeAllRanges();
        win.getSelection().addRange(range);

        ctx.paste.cleanPaste('<p>Mid</p><ol><li>ordered nested</li></ol>');

        const list = topList(ctx.editable);
        check(list.nodeName.toLowerCase() === 'ol', 'case4 enclosing ordered list stays ordered');
        check(list.children[list.children.length - 1].textContent === 'Five',
            'case4 unselected later item preserved, no duplicate numbering');
        check(ctx.editable.textContent.includes('One '), 'case4 text before cross-item selection retained');
        check(ctx.editable.textContent.includes(' four'), 'case4 text after cross-item selection retained');
        check(!!ctx.editable.querySelector('ol ol > li'), 'case4 nested ordered list stays inside an li');
        check(!ctx.editable.querySelector('ol p'), 'case4 paragraphs never become children of an ordered list');
    }

    // ---- case 5: empty li inside the pasted list survives ---------------------
    {
        const ctx = createEditor('<ul><li>caret here</li></ul>');
        selectText(ctx.editable.querySelector('li'), 0, 0);
        ctx.paste.cleanPaste('<ul><li></li><li>kept</li></ul>');

        const emptyLi = Array.from(ctx.editable.querySelectorAll('li'))
            .find(el => el.textContent === '' && !el.querySelector('ul,ol'));
        check(!!emptyLi, 'case5 empty pasted li is preserved');
        check(ctx.editable.textContent.includes('kept'), 'case5 non-empty pasted li present');
    }

    // ---- case 6: bold anchor keeps href and inline styling -------------------
    {
        const ctx = createEditor('<ul><li>anchor caret</li></ul>');
        selectText(ctx.editable.querySelector('li'), 0, 0);
        ctx.paste.cleanPaste('<ul><li><b><a href="https://example.test/path">link text</a></b></li></ul>');

        const anchor = ctx.editable.querySelector('a');
        check(!!anchor && anchor.getAttribute('href') === 'https://example.test/path',
            'case6 anchor href survives cleanup');
        check(anchor.closest('b') !== null, 'case6 bold wrapper remains around the anchor');
        check(anchor.textContent === 'link text', 'case6 anchor text preserved');
        check(!anchor.hasAttribute('style') && !anchor.hasAttribute('class'),
            'case6 cleanAttrs still strips style/class while keeping the link');
    }

    // ---- case 7: ordered lists at multiple nesting levels --------------------
    {
        const ctx = createEditor('<ol><li>top caret</li></ol>');
        selectText(ctx.editable.querySelector('li'), 0, 0);
        ctx.paste.cleanPaste('<ol><li>level one<ol><li>level two</li></ol></li></ol>');

        const allOl = ctx.editable.querySelectorAll('ol');
        check(allOl.length === 3, 'case7 three ordered list levels, got ' + allOl.length);
        const deepest = allOl[allOl.length - 1];
        check(deepest.children[0].textContent === 'level two', 'case7 deepest ordered list keeps its item');
        check(!ctx.editable.querySelector('p'), 'case7 no paragraph wrapper leaks into the list');
        check(topList(ctx.editable).children.length === 2, 'case7 pasted item and original item coexist');
    }

    // ---- case 8: plain text paste (single and multi line) --------------------
    {
        const ctx = createEditor('<ul><li>plain caret tail</li><li>sibling</li></ul>');
        selectText(ctx.editable.querySelector('li'), 6, 6);
        ctx.paste.doPaste(undefined, 'inline text', ctx.editable);
        check(ctx.editable.textContent.includes('inline text'), 'case8a single-line plain text inserted');
        check(!ctx.editable.querySelector('p'), 'case8a single line stays inline without a paragraph');

        const ctx2 = createEditor('<ul><li>multi caret</li><li>sibling</li></ul>');
        selectText(ctx2.editable.querySelector('li'), 6, 6);
        ctx2.paste.doPaste(undefined, 'line one\nline two', ctx2.editable);
        check(ctx2.editable.textContent.includes('line one') && ctx2.editable.textContent.includes('line two'),
            'case8b multi-line plain text split across blocks');
        check(!ctx2.editable.querySelector('ul p, ol p'), 'case8b plain text blocks never nest inside a list');
        check(ctx2.editable.textContent.includes('sibling'), 'case8b sibling survives plain text paste');
    }

    // ---- case 9: illegal paragraph-wrapped list is flattened -----------------
    {
        const ctx = createEditor('<ul><li>wrap caret</li></ul>');
        selectText(ctx.editable.querySelector('li'), 0, 0);
        ctx.paste.cleanPaste('<p>lead<ul><li>inside</li></ul>tail</p>');

        check(!ctx.editable.querySelector('p ul, p ol'), 'case9 list is hoisted out of the paragraph');
        check(['lead', 'inside', 'tail'].every(t => ctx.editable.textContent.includes(t)),
            'case9 all three content parts retained after flattening');
    }

    // ---- case 10: inline styling on both sides of the selection --------------
    {
        const ctx = createEditor('<ul><li><i>keep start</i> middle <b>keep end</b></li></ul>');
        selectText(ctx.editable.querySelector('li'), 11, 17); // "middle"
        check(selectedText() === 'middle', 'case10 selection targets the middle text');
        ctx.paste.cleanPaste('<p>NEW</p>');

        check(!!ctx.editable.querySelector('i') && ctx.editable.querySelector('i').textContent === 'keep start',
            'case10 leading inline style kept');
        check(!!ctx.editable.querySelector('b') && ctx.editable.querySelector('b').textContent === 'keep end',
            'case10 trailing inline style kept');
        check(!ctx.editable.textContent.includes('middle'), 'case10 selected middle replaced');
        check(ctx.editable.textContent.includes('NEW'), 'case10 new content inserted');
    }

    // ---- case 11: real paste event path through the clipboard handler --------
    {
        const ctx = createEditor('<ul><li>event <b>pick</b> path</li><li>untouched</li></ul>');
        selectText(ctx.editable.querySelector('li'), 6, 10); // "pick"

        const dataTransfer = new DataTransfer();
        dataTransfer.setData('text/html', '<p>Event</p><ul><li>nested event</li></ul>');
        const pasteEvent = new ClipboardEvent('paste', {
            bubbles: true,
            cancelable: true,
            clipboardData: dataTransfer
        });
        ctx.editable.dispatchEvent(pasteEvent);

        check(pasteEvent.defaultPrevented, 'case11 paste event is prevented and handled internally');
        check(!/pick/.test(ctx.editable.textContent), 'case11 selection replaced through the real paste event');
        check(!!ctx.editable.querySelector('li ul'), 'case11 nested list created through the paste event path');
        check(ctx.editable.textContent.includes('untouched'), 'case11 sibling untouched through the paste event path');
    }

    // ---- case 12: one undo restores content and the original selection -------
    {
        const ctx = createEditor(
            '<ul><li>Undo <b>middle</b> tail</li><li>Keep sibling</li></ul>'
        );
        const li = ctx.editable.querySelector('li');
        const range = selectText(li, 5, 11); // "middle"
        const contentBefore = ctx.editable.innerHTML;
        const selectionBefore = currentSelectionState(ctx.editable);
        check(range.toString() === 'middle', 'case12 pre-paste selection established');

        ctx.paste.cleanPaste('<p>Pasted block</p><ul><li>pasted nested</li></ul>');
        check(ctx.editable.innerHTML !== contentBefore, 'case12 paste changed the content');

        const undone = doc.execCommand('undo');
        check(undone === true, 'case12 native undo command executes');
        check(ctx.editable.innerHTML === contentBefore,
            'case12 a single undo restores the exact pre-paste content');
        check(ctx.editable.textContent.includes('middle') && ctx.editable.textContent.includes('Keep sibling'),
            'case12 undone content includes replaced text and the sibling');

        const selectionAfterUndo = currentSelectionState(ctx.editable);
        check(selectionAfterUndo.start === selectionBefore.start &&
            selectionAfterUndo.end === selectionBefore.end,
            'case12 undo restores the original selection offsets');
    }
}
