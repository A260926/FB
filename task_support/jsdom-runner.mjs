// Local verification harness: runs the same tests/feature-cases.mjs that the browser page runs,
// using jsdom as the DOM. The grading path remains task_support/browser.mjs + task_support/feature.html.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { JSDOM } from 'jsdom';

const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dom = new JSDOM('<!doctype html><html><body></body></html>', {
    url: 'http://localhost/',
    pretendToBeVisual: true
});
const { window } = dom;

// Knockout references browser globals by bare names, so expose the jsdom ones globally.
function setGlobal(name, value) {
    Object.defineProperty(globalThis, name, { value: value, configurable: true, writable: true });
}
setGlobal('window', window);
setGlobal('document', window.document);
setGlobal('navigator', window.navigator);
setGlobal('HTMLElement', window.HTMLElement);
setGlobal('HTMLUnknownElement', window.HTMLUnknownElement);
setGlobal('DocumentFragment', window.DocumentFragment);
setGlobal('Node', window.Node);
setGlobal('Event', window.Event);
setGlobal('MutationObserver', window.MutationObserver);

const bundle = fs.readFileSync(path.join(repoRoot, '.task-build', 'knockout.js'), 'utf8');
window.eval(bundle);
globalThis.ko = window.ko;

let n = 0;
function check(x, m) {
    n++;
    if (!x) throw new Error(m);
}

try {
    const cases = await import(pathToFileURL(path.join(repoRoot, 'tests', 'feature-cases.mjs')).href);
    if (typeof cases.run !== 'function') throw new Error('run function missing');
    await cases.run(check);
    if (n < 8) throw new Error('at least eight meaningful checks required');
    console.log('TARGET_CASES_OK:' + n);
} catch (e) {
    console.error('FAIL:' + (e.stack || e));
    process.exitCode = 1;
}
