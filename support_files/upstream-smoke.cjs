// Baseline only: exercise the upstream field protocol; no multi-frame behavior.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

process.chdir(path.join(__dirname, '..'));
const messages = [];
const events = [];
const field = {
  value: 'seed text', selectionStart: 1, selectionEnd: 4, dataset: {},
  closest: () => null,
  classList: { contains: () => false },
  addEventListener() {}, removeEventListener() {},
  dispatchEvent(event) { events.push(event.type); },
};
class StubEvent {
  constructor(type, options = {}) { this.type = type; Object.assign(this, options); }
}
const context = vm.createContext({
  console, document: { title: 'Seed document' }, location: { host: 'seed.local' },
  optionsStorage: { getAll: async () => ({ notifyOnConnect: false }) },
  GThumane: {},
  KeyboardEvent: StubEvent, CompositionEvent: StubEvent, CustomEvent: StubEvent,
  setTimeout() {}, clearTimeout() {}, setInterval() {},
});
const original = fs.readFileSync('source/ghost-text.js', 'utf8');
// Replace only the two external UI/options imports with boundary stubs above.
const source = original.replace(/^import .*;\r?\n/gm, '');
assert.equal((original.match(/^import /gm) || []).length, 2);
vm.runInContext(source + '\nglobalThis.AuthorField = GhostTextField;', context,
  { filename: 'source/ghost-text.js' });
const instance = new context.AuthorField(field);
instance.port = { postMessage: text => messages.push(JSON.parse(text)) };
instance.send();
assert.deepEqual(messages[0], {
  title: 'Seed document', url: 'seed.local', syntax: '', text: 'seed text',
  selections: [{ start: 1, end: 4 }],
});
instance.receive({ data: JSON.stringify({
  text: 'editor text', selections: [{ start: 2, end: 6 }],
}) });
assert.equal(field.value, 'editor text');
assert.equal(field.selectionStart, 2);
assert.equal(field.selectionEnd, 6);
assert.deepEqual(events, ['keydown', 'keypress', 'textInput', 'input', 'keyup']);
instance.send({ detail: { ghostTextSyntheticEvent: true } });
assert.equal(messages.length, 1);
console.log('UPSTREAM_PROTOCOL_OK text selections synthetic-echo');
