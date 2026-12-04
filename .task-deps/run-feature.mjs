// Runs the real tests/feature-cases.mjs under jsdom with clipboard/undo shims.
// The production code path is exercised unchanged; only browser-only globals are emulated.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { JSDOM } from '../.task-deps/node_modules/jsdom/lib/api.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..');
const bundle = fs.readFileSync(path.join(repo, 'dist/js/medium-editor.js'), 'utf8');

const dom = new JSDOM('<!doctype html><html><body></body></html>', {
    pretendToBeVisual: true,
    runScripts: 'outside-only'
});
const { window } = dom;
const doc = window.document;

// ---- clipboard shims -------------------------------------------------------
class FakeDataTransfer {
    constructor() {
        this._map = new Map();
    }
    get types() {
        return Array.from(this._map.keys());
    }
    setData(type, value) {
        this._map.set(type, String(value));
    }
    getData(type) {
        return this._map.has(type) ? this._map.get(type) : '';
    }
}
class FakeClipboardEvent extends window.Event {
    constructor(type, init) {
        super(type, init);
        this.clipboardData = init.clipboardData || null;
    }
}
window.DataTransfer = FakeDataTransfer;
window.ClipboardEvent = FakeClipboardEvent;

// ---- editing command shims with a native-style undo stack ------------------
const undoStack = [];

doc.queryCommandSupported = function () { return false; };
doc.execCommand = function (command, ui, value) {
    if (command === 'insertHTML') {
        const sel = doc.getSelection();
        if (!sel.rangeCount) {
            return false;
        }
        const range = sel.getRangeAt(0);
        const active = doc.activeElement;
        undoStack.push({
            editable: active,
            html: active ? active.innerHTML : '',
            selection: active ? window.MediumEditor.selection.exportSelection(active, doc) : null
        });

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
    }
    if (command === 'undo') {
        const entry = undoStack.pop();
        if (!entry || !entry.editable) {
            return false;
        }
        entry.editable.innerHTML = entry.html;
        const ev = new window.InputEvent('input', { bubbles: true, inputType: 'historyUndo' });
        entry.editable.dispatchEvent(ev);
        return true;
    }
    return false;
};

window.eval(bundle);

// Expose the jsdom window globals as Node ESM globals so the browser-style test
// module (bare document/window/NodeFilter identifiers) can run unchanged.
for (const key of ['document', 'window', 'MediumEditor', 'NodeFilter', 'DataTransfer',
    'ClipboardEvent', 'InputEvent', 'Range', 'Selection']) {
    globalThis[key] = window[key];
}

// ---- run the real test module ----------------------------------------------
const mod = await import(pathToFileURL(path.join(repo, 'tests/feature-cases.mjs')).href);
let passed = 0;
function check(cond, msg) {
    if (!cond) {
        throw new Error(msg);
    }
    passed += 1;
}

try {
    await mod.run(check);
    console.log('TARGET_CASES_OK:' + passed);
} catch (err) {
    console.error('FAIL:', err && err.stack ? err.stack : err);
    process.exit(1);
}
