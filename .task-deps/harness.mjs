// Throwaway logic harness: runs the real dist bundle under jsdom with a minimal
// insertHTML polyfill so the structured-paste algorithm can be exercised without
// a browser (the sandbox here cannot launch Chrome).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { JSDOM } from '../.task-deps/node_modules/jsdom/lib/api.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..');
const bundle = fs.readFileSync(path.join(repo, 'dist/js/medium-editor.js'), 'utf8');

export function createHarness(initialHtml) {
    const dom = new JSDOM(
        '<!doctype html><html><body><div class="editor" contenteditable="true">' + initialHtml + '</div></body></html>',
        { pretendToBeVisual: true, runScripts: 'outside-only' }
    );
    const { window } = dom;
    const doc = window.document;

    // jsdom has no editing commands; emulate the one command the paste path relies on.
    doc.queryCommandSupported = function () { return false; };
    doc.execCommand = function (command, ui, value) {
        if (command !== 'insertHTML') {
            return false;
        }
        const sel = doc.getSelection();
        if (!sel.rangeCount) {
            return false;
        }
        const range = sel.getRangeAt(0);
        range.deleteContents();
        const holder = doc.createElement('div');
        holder.innerHTML = value;
        const frag = doc.createDocumentFragment();
        let lastNode = null;
        while (holder.firstChild) {
            lastNode = frag.appendChild(holder.firstChild);
        }
        range.insertNode(frag);
        if (lastNode) {
            const next = doc.createRange();
            next.setStartAfter(lastNode);
            next.collapse(true);
            sel.removeAllRanges();
            sel.addRange(next);
        }
        if (doc.execCommand.callListeners) {
            doc.execCommand.callListeners([command, ui, value], true);
        }
        return true;
    };

    window.eval(bundle);
    const MediumEditor = window.MediumEditor;

    const editor = new MediumEditor('.editor', {
        toolbar: false,
        placeholder: false,
        paste: { forcePlainText: true, cleanPastedHTML: true }
    });
    const editable = editor.elements[0];
    const pasteExt = editor.getExtensionByName('paste');

    return { dom, window, doc, MediumEditor, editor, editable, pasteExt };
}

// Select a character span inside the editable, described by visible-text offsets
// relative to the given root element.
export function selectTextRange(h, root, start, end) {
    const { doc } = h;
    const walker = doc.createTreeWalker(root, doc.defaultView.NodeFilter.SHOW_TEXT, null, false);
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
    const sel = doc.getSelection();
    sel.removeAllRanges();
    sel.addRange(range);
    return range;
}

export function caretTextOffset(h, root) {
    const { doc } = h;
    const sel = doc.getSelection();
    if (!sel.rangeCount) {
        return null;
    }
    const range = sel.getRangeAt(0);
    const pre = doc.createRange();
    pre.selectNodeContents(root);
    pre.setEnd(range.startContainer, range.startOffset);
    return { offset: pre.toString().length, collapsed: range.collapsed, text: root.textContent };
}
