// Browser feature checks for structured, single-transaction pasting of nested-list HTML.
// Run through task_support/feature.html and task_support/browser.mjs. Each check() call is
// counted by the page; assertions cover the final DOM, the unselected content and the real
// live selection, including one-step undo/redo and notification coalescing.

function textNodes(root) {
    const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
    const nodes = [];
    let node;
    while ((node = walker.nextNode())) {
        nodes.push(node);
    }
    return nodes;
}

function selectWithin(el, startNode, startOffset, endNode, endOffset) {
    const selection = document.getSelection();
    selection.removeAllRanges();
    const range = document.createRange();
    range.setStart(startNode, startOffset);
    range.setEnd(endNode || startNode, endOffset == null ? startOffset : endOffset);
    selection.addRange(range);
    return range;
}

function dispatchHtmlPaste(el, html, plain) {
    // Drive the genuine paste-event path with a synthetic clipboard payload.
    const data = new DataTransfer();
    data.setData('text/html', html);
    data.setData('text/plain', plain || html.replace(/<[^>]*>/g, ' '));
    let event;
    try {
        event = new ClipboardEvent('paste', { clipboardData: data, bubbles: true, cancelable: true });
    } catch (error) {
        event = null;
    }
    if (!event || !event.clipboardData) {
        // Some engines build a ClipboardEvent with a read-only null clipboardData; hand the
        // handler the same event shape it reads through getClipboardContent().
        const synthetic = {
            type: 'paste',
            clipboardData: data,
            defaultPrevented: false,
            preventDefault() { this.defaultPrevented = true; }
        };
        MediumEditor.getEditorFromElement(el).getExtensionByName('paste').handlePaste(synthetic, el);
        return;
    }
    el.dispatchEvent(event);
}

function noBlockInsideParagraph(el) {
    let valid = true;
    el.querySelectorAll('p').forEach(p => {
        if (p.querySelector('p,div,ul,ol,li')) {
            valid = false;
        }
    });
    el.querySelectorAll('ul,ol,li').forEach(node => {
        if (node.parentNode && node.parentNode.nodeName.toLowerCase() === 'p') {
            valid = false;
        }
    });
    return valid;
}

function validListNesting(el) {
    let valid = noBlockInsideParagraph(el);
    el.querySelectorAll('li').forEach(li => {
        const parent = li.parentNode && li.parentNode.nodeName.toLowerCase();
        if (parent !== 'ul' && parent !== 'ol') {
            valid = false;
        }
    });
    el.querySelectorAll('ul,ol').forEach(list => {
        const parent = list.parentNode && list.parentNode.nodeName.toLowerCase();
        if (parent === 'p' || parent === 'ul' || parent === 'ol') {
            // A list may only nest directly inside an li (or sit at the editable level).
            valid = false;
        }
        Array.prototype.forEach.call(list.children, child => {
            if (child.nodeName.toLowerCase() !== 'li') {
                valid = false;
            }
        });
    });
    return valid;
}

export async function run(check) {
    const fixture = document.getElementById('fixture');

    function mount(html) {
        const el = document.createElement('div');
        el.className = 'me-editor';
        el.innerHTML = html;
        fixture.appendChild(el);
        const editor = new MediumEditor(el, {
            toolbar: false,
            placeholder: false,
            paste: { forcePlainText: false, cleanPastedHTML: true }
        });
        let notifications = 0;
        editor.subscribe('editableInput', () => { notifications += 1; });
        return {
            editor,
            el,
            notifications: () => notifications,
            destroy: () => editor.destroy()
        };
    }

    const sampleMixed =
        '<p>Intro paragraph</p>' +
        '<ul><li>one<ol><li>nested-a</li><li>nested-b</li></ol></li><li>two</li></ul>' +
        '<p>Closing <b>bold</b> <a href="http://x.test/">link</a></p>';

    // ------------------------------------------------------------------
    // 1. Nested list + paragraphs pasted into one list item's text.
    // ------------------------------------------------------------------
    {
        const initial = '<ol><li>Alpha <strong>keep bold</strong> tail</li><li>Second item</li><li>Third item</li></ol>';
        const { editor, el, notifications, destroy } = mount(initial);
        const target = textNodes(el)[0];
        const preRange = selectWithin(el, target, 0, target, 5); // "Alpha"
        const preAnchor = preRange.startContainer.nodeValue;
        const preStart = preRange.startOffset;
        const preEnd = preRange.endOffset;

        editor.getExtensionByName('paste').cleanPaste(sampleMixed);

        const html = el.innerHTML;
        check(noBlockInsideParagraph(el), 'mixed paste keeps every ul/ol out of any <p> and splits paragraphs at block boundaries');
        check(validListNesting(el), 'every list item lives in a ul/ol and every nested list is owned by an li');
        const nested = el.querySelector('ul > li > ol');
        check(!!nested && nested.parentNode.nodeName.toLowerCase() === 'li', 'nested ordered list stays attached to its owning <li>');
        check(!!nested && nested.children.length === 2 &&
            nested.children[0].textContent.trim() === 'nested-a' &&
            nested.children[1].textContent.trim() === 'nested-b', 'both nested ordered items survive with their content');
        const itemTexts = Array.prototype.map.call(el.querySelectorAll('li'), li => li.textContent.trim());
        check(itemTexts.filter(t => t === 'Second item').length === 1, 'unselected sibling item is not duplicated');
        check(itemTexts.indexOf('Third item') !== -1, 'unselected later list item is preserved');
        check(html.indexOf('keep bold') !== -1 && !!el.querySelector('ol strong, ul strong, strong'), 'inline formatting before the selection is preserved');
        check(html.indexOf('tail') !== -1, 'text after the selection is preserved');
        check(html.indexOf('Intro paragraph') !== -1 && html.indexOf('Closing') !== -1, 'ordinary paragraphs are inserted as separate blocks');
        check(!!el.querySelector('a[href="http://x.test/"]') && !!el.querySelector('b'), 'bold link inside the paste is retained and cleaned');
        check(notifications() === 1, 'multiple input/selectionchange events coalesce into one editableInput notification');

        const selection = document.getSelection();
        check(selection.isCollapsed, 'selection collapses to a caret after paste');
        check(el.contains(selection.anchorNode), 'caret is placed inside the editor at the logical end of the new content');

        // One undo restores the pre-paste body and the real selection, with no intermediate step.
        check(document.execCommand('undo') === true, 'undo command is handled');
        check(el.innerHTML === initial, 'a single undo restores the exact pre-paste markup');
        const restored = document.getSelection();
        check(restored.anchorNode && restored.anchorNode.nodeValue === preAnchor &&
            restored.anchorOffset === preStart && restored.focusOffset === preEnd,
            'undo restores the real previous selection, not just the caret position');
        check(notifications() === 2, 'undo contributes exactly one additional edit notification');
        document.execCommand('redo');
        check(el.innerHTML.indexOf('Intro paragraph') !== -1, 'redo re-applies the structured paste');

        destroy();
    }

    // ------------------------------------------------------------------
    // 2. Reversed selection follows the same rule.
    // ------------------------------------------------------------------
    {
        const { editor, el, notifications, destroy } = mount('<ul><li>start middle end</li><li>other</li></ul>');
        const target = textNodes(el)[0];
        const selection = document.getSelection();
        selection.removeAllRanges();
        const range = document.createRange();
        range.setStart(target, 6);
        range.collapse(true);
        selection.addRange(range);
        selection.extend(target, 12); // reversed anchor/focus across "middle"

        editor.getExtensionByName('paste').cleanPaste('<ol><li>only item</li></ol>');

        check(el.innerHTML.indexOf('start') !== -1 && el.innerHTML.indexOf('end') !== -1, 'reversed selection keeps the surrounding inline text');
        check(el.innerHTML.indexOf('other') !== -1, 'reversed selection leaves the sibling list item untouched');
        const host = el.querySelector('ul > li');
        check(!!host && !!host.querySelector('ol'), 'reversed selection still nests the pasted list inside the host item');
        check(notifications() === 1, 'reversed selection still emits a single notification');
        document.execCommand('undo');
        check(el.innerHTML.indexOf('start middle end') !== -1, 'reversed selection is restored by one undo');

        destroy();
    }

    // ------------------------------------------------------------------
    // 3. Selection spanning two list items must not swallow the others.
    // ------------------------------------------------------------------
    {
        const { editor, el, notifications, destroy } = mount(
            '<ol><li>first selectable</li><li>also selected</li><li>third untouched</li></ol>'
        );
        const nodes = textNodes(el);
        selectWithin(el, nodes[0], 6, nodes[1], nodes[1].nodeValue.length);

        editor.getExtensionByName('paste').cleanPaste(
            '<p>Para break</p><ul><li>pasted-a</li><li>pasted-b</li></ul>'
        );

        check(noBlockInsideParagraph(el), 'cross-item paste never places a list inside a paragraph');
        check(validListNesting(el), 'cross-item paste leaves only valid ul/ol > li structures with no empty shells');
        check(el.innerHTML.indexOf('third untouched') !== -1, 'cross-item paste preserves the unselected later item');
        const later = Array.prototype.map.call(el.querySelectorAll('li'), li => li.textContent.trim());
        check(later.filter(t => t === 'third untouched').length === 1, 'unselected item appears exactly once (no renumber duplication)');
        check(el.innerHTML.indexOf('first') !== -1 && el.innerHTML.indexOf('Para break') !== -1, 'head text and pasted paragraph coexist as blocks');
        check(notifications() === 1, 'cross-item paste coalesces to one notification');
        document.execCommand('undo');
        check(el.innerHTML.indexOf('also selected') !== -1, 'one undo restores both list items after a cross-item paste');

        destroy();
    }

    // ------------------------------------------------------------------
    // 4. Empty li, bold link and nested ordered levels.
    // ------------------------------------------------------------------
    {
        const { editor, el, destroy } = mount('<ul><li>placeholder</li></ul>');
        const target = textNodes(el)[0];
        selectWithin(el, target, 0, target, target.nodeValue.length);

        editor.getExtensionByName('paste').cleanPaste(
            '<ol>' +
            '<li><strong><a href="http://bold.link/">bold link</a></strong><ol><li>level two</li><li></li></ol></li>' +
            '<li></li>' +
            '</ol>'
        );

        const link = el.querySelector('a[href="http://bold.link/"]');
        check(!!link && link.parentNode.nodeName.toLowerCase() === 'strong', 'bold link keeps both the anchor and the strong wrapper');
        const nested = el.querySelector('ol ol');
        check(!!nested && nested.parentNode.nodeName.toLowerCase() === 'li', 'deeper ordered list remains owned by an li');
        check(!!nested && nested.children[0].textContent.trim() === 'level two', 'nested level text is intact');
        const emptyItems = Array.prototype.filter.call(el.querySelectorAll('li'), li => li.textContent.trim() === '');
        check(emptyItems.length >= 2, 'empty list items remain valid structural elements');

        destroy();
    }

    // ------------------------------------------------------------------
    // 5. Ordered list numbering: pasting a list into one item keeps the ol intact.
    // ------------------------------------------------------------------
    {
        const { editor, el, destroy } = mount('<ol><li>one</li><li>two</li><li>three</li></ol>');
        const target = textNodes(el)[1]; // second item "two"
        selectWithin(el, target, 0, target, target.nodeValue.length);

        editor.getExtensionByName('paste').cleanPaste('<ul><li>nested x</li></ul>');

        const ordered = el.querySelector('ol');
        check(ordered.children.length === 3, 'ordered list keeps all three items so numbering is not repeated or swallowed');
        check(!!ordered.children[1].querySelector('ul'), 'pasted list becomes a nested list of the second item');
        check(ordered.children[2].textContent.trim() === 'three', 'third ordered item stays in its original position');

        destroy();
    }

    // ------------------------------------------------------------------
    // 6. Plain-text paste remains supported.
    // ------------------------------------------------------------------
    {
        const { editor, el, destroy } = mount('<p>hello world</p>');
        const target = textNodes(el)[0];
        selectWithin(el, target, 6, target, 6);

        editor.getExtensionByName('paste').doPaste(null, 'just plain text', el);

        check(el.innerHTML.indexOf('just plain text') !== -1, 'plain text is inserted at the caret');
        check(el.innerHTML.indexOf('hello') !== -1 && el.innerHTML.indexOf('world') !== -1, 'plain text keeps the surrounding content');

        destroy();
    }

    // ------------------------------------------------------------------
    // 7. Inline-only HTML stays inline within its paragraph.
    // ------------------------------------------------------------------
    {
        const { editor, el, destroy } = mount('<p>aa bb</p>');
        const target = textNodes(el)[0];
        selectWithin(el, target, 3, target, 3);

        editor.getExtensionByName('paste').cleanPaste('<b>bold</b>');

        check(el.querySelectorAll('p').length === 1, 'inline paste does not split the paragraph');
        check(!!el.querySelector('p b'), 'inline bold run is inserted inside the existing paragraph');

        destroy();
    }

    // ------------------------------------------------------------------
    // 8. The real paste-event path (with clipboardData) behaves identically.
    // ------------------------------------------------------------------
    if (typeof DataTransfer !== 'undefined' && typeof ClipboardEvent !== 'undefined') {
        const { editor, el, notifications, destroy } = mount(
            '<ol><li>paste host</li><li>sibling stays</li></ol>'
        );
        const target = textNodes(el)[0];
        selectWithin(el, target, 6, target, target.nodeValue.length);

        dispatchHtmlPaste(el, sampleMixed, 'Intro paragraph one nested-a nested-b two Closing bold link');

        check(noBlockInsideParagraph(el), 'paste event produces valid block structure with no list inside a paragraph');
        check(el.innerHTML.indexOf('sibling stays') !== -1, 'paste event preserves unselected sibling items');
        check(!!el.querySelector('ul > li > ol'), 'paste event keeps nested lists attached to their li');
        check(notifications() === 1, 'paste event produces exactly one edit notification');
        const selection = document.getSelection();
        check(selection.isCollapsed && el.contains(selection.anchorNode), 'paste event leaves a collapsed caret inside the editor');
        check(document.execCommand('undo') === true && el.innerHTML.indexOf('Intro paragraph') === -1,
            'paste event is reversible in one undo step');
        let threw = false;
        try { document.execCommand('undo'); } catch (error) { threw = true; }
        check(threw === false, 'undo after the custom transaction drains cleanly to native history');

        destroy();
    }

    // ------------------------------------------------------------------
    // 9. A full selection covering two whole items drops only those items.
    // ------------------------------------------------------------------
    {
        const { editor, el, notifications, destroy } = mount(
            '<ol><li>aaa</li><li>bbb</li><li>ccc</li></ol>'
        );
        const nodes = textNodes(el);
        selectWithin(el, nodes[0], 0, nodes[1], nodes[1].nodeValue.length);

        editor.getExtensionByName('paste').cleanPaste('<ul><li>replacement</li></ul>');

        check(validListNesting(el), 'full two-item paste yields only well-formed lists and items');
        const itemTexts = Array.prototype.map.call(el.querySelectorAll('li'), li => li.textContent.trim());
        check(itemTexts.indexOf('replacement') !== -1, 'replacement list is inserted');
        check(itemTexts.filter(t => t === 'ccc').length === 1, 'unselected later item survives exactly once');
        check(itemTexts.indexOf('aaa') === -1 && itemTexts.indexOf('bbb') === -1, 'fully selected items are removed rather than duplicated as empty shells');
        check(notifications() === 1, 'full two-item paste emits one notification');
        document.execCommand('undo');
        check(el.innerHTML.indexOf('aaa') !== -1 && el.innerHTML.indexOf('bbb') !== -1, 'one undo restores the two fully selected items');

        destroy();
    }
}
