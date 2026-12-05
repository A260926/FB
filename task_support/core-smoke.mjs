import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { JSDOM } from 'jsdom';

const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dom = new JSDOM('<!doctype html><html><body></body></html>', { url: 'http://localhost/', pretendToBeVisual: true });
const { window } = dom;
function setGlobal(name, value) { Object.defineProperty(globalThis, name, { value, configurable: true, writable: true }); }
for (const [k, v] of Object.entries({ window, document: window.document, navigator: window.navigator, HTMLElement: window.HTMLElement, HTMLUnknownElement: window.HTMLUnknownElement, DocumentFragment: window.DocumentFragment, Node: window.Node, Event: window.Event, MutationObserver: window.MutationObserver })) setGlobal(k, v);
window.eval(fs.readFileSync(path.join(repoRoot, '.task-build', 'knockout.js'), 'utf8'));
globalThis.ko = window.ko;
const nextTick = (ms = 20) => new Promise(r => setTimeout(r, ms));
let failures = 0;
console.assert = (cond, msg) => { if (!cond) { failures++; console.error('ASSERT FAIL:', msg); } };

// Mirrors task_support/baseline.html
const name = ko.observable('Ada'), greeting = ko.computed(() => name() + '!');
const root = document.createElement('div');
root.innerHTML = "<input data-bind='value: name'><span data-bind='text: greeting'></span>";
document.body.appendChild(root);
ko.applyBindings({ name, greeting }, root);
console.assert(root.querySelector('span').textContent === 'Ada!', 'initial computed');
name('Grace');
console.assert(root.querySelector('span').textContent === 'Grace!', 'computed update');
const input = root.querySelector('input');
input.value = 'Lin';
input.dispatchEvent(new window.Event('change', { bubbles: true }));
console.assert(name() === 'Lin', 'two way value');

// Core control-flow + template + custom element regression coverage
const items = ko.observableArray([{ id: 1 }, { id: 2 }]);
const show = ko.observable(true);
ko.components.register('core-comp', {
    viewModel: function (params) { this.msg = params.msg; },
    template: '<b data-bind="text: msg"></b>'
});
const r2 = document.createElement('div');
r2.innerHTML =
    "<!-- ko if: show --><ul data-bind='foreach: items'><li data-bind='text: id'></li></ul><!-- /ko -->" +
    "<div data-bind='component: { name: \"core-comp\", params: { msg: m } }'></div>" +
    "<core-comp params='msg: m'></core-comp>";
document.body.appendChild(r2);
const m = ko.observable('hi');
ko.applyBindings({ items, show, m }, r2);
await nextTick();
console.assert(r2.querySelectorAll('li').length === 2, 'foreach renders');
console.assert(r2.querySelectorAll('b').length === 2 && r2.querySelector('b').textContent === 'hi', 'component binding and custom element');
items.push({ id: 3 });
await nextTick();
console.assert(r2.querySelectorAll('li').length === 3, 'observableArray updates');
show(false);
await nextTick();
console.assert(!r2.querySelector('ul'), 'if removes DOM');
m('bye');
await nextTick();
console.assert(Array.from(r2.querySelectorAll('b')).every(b => b.textContent === 'bye'), 'component params reactive');

// Anonymous template via $componentTemplateNodes still works alongside slots (rendered inside the
// component, these nodes bind in the child context, so the caller VM is reached via $parent)
ko.components.register('wrapper-comp', { template: '<section data-bind="template: { nodes: $componentTemplateNodes }"></section>' });
const r3 = document.createElement('div');
r3.innerHTML = '<div data-bind="component: \'wrapper-comp\'"><span data-bind="text: $parent.m"></span></div>';
document.body.appendChild(r3);
ko.applyBindings({ m }, r3);
await nextTick();
console.assert(r3.querySelector('section span').textContent === 'bye', 'legacy $componentTemplateNodes still works');

// Repeated mount/unmount of a slotted component must not leak registry instances
ko.components.register('leak-comp', {
    template: '<div data-bind="slot: { name: \'q\' }"><span>fb</span></div>'
});
const key = ko.components._slotSupport.registryDomDataKey;
for (let i = 0; i < 5; i++) {
    const r = document.createElement('div');
    r.innerHTML = '<div data-bind="component: \'leak-comp\'"><template data-bind="slot: \'q\'"><b data-bind="text: m"></b></template></div>';
    document.body.appendChild(r);
    ko.applyBindings({ m }, r);
    await nextTick();
    console.assert(!!r.querySelector('b'), 'slotted component renders');
    ko.removeNode(r);
}
ko.removeNode(root);
ko.removeNode(r2);
ko.removeNode(r3);
await nextTick(30);
let liveRegistries = 0;
document.querySelectorAll('*').forEach(el => { if (ko.utils.domData.get(el, key)) liveRegistries++; });
console.assert(liveRegistries === 0, 'no leaked slot registries after unmount, got ' + liveRegistries);

if (failures) {
    console.error(failures + ' assertion(s) failed');
    process.exitCode = 1;
} else {
    console.log('CORE_SMOKE_OK');
}
