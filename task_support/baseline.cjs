// environment probe: existing lifecycle only, no live-status implementation.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
class Element extends EventTarget {
  constructor(id, parent = null) { super(); this.id = id; this.parentElement = parent; this.attrs = new Map(); }
  setAttribute(k, v) { this.attrs.set(k, String(v)); }
  getAttribute(k) { return this.attrs.get(k) ?? null; }
  hasAttribute(k) { return this.attrs.has(k); }
  removeAttribute(k) { this.attrs.delete(k); }
  querySelectorAll() { return []; }
  querySelector() { return null; }
  closest(selector) {
    if (selector === '[aria-modal="true"]') {
      for (let n = this; n; n = n.parentElement) if (n.getAttribute('aria-modal') === 'true') return n;
    }
    return null;
  }
  focus() { document.activeElement = this; }
}
const document = new EventTarget();
document.readyState = 'loading';
document.body = new Element('body');
document.activeElement = document.body;
document.querySelectorAll = () => [];
const context = { document, window: {}, Event, CustomEvent, module: { exports: {} }, exports: {} };
vm.runInNewContext(fs.readFileSync('dist/a11y-dialog.js', 'utf8'), context, { filename: 'dist/a11y-dialog.js' });
const Dialog = context.module.exports;
const opener = new Element('opener'); opener.focus();
const parent = new Element('parent'), child = new Element('child', parent);
const a = new Dialog(parent), b = new Dialog(child);
const seen = [];
for (const type of ['show', 'hide', 'destroy']) a.on(type, (el) => { assert.equal(el, parent); seen.push(type); });
assert.equal(parent.getAttribute('aria-hidden'), 'true');
a.show(); a.show();
assert.equal(a.shown, true); assert.equal(document.activeElement, parent);
assert.equal(parent.getAttribute('aria-hidden'), null);
b.show();
const escape = new Event('keydown', { cancelable: true }); Object.defineProperty(escape, 'key', { value: 'Escape' });
document.dispatchEvent(escape);
assert.equal(b.shown, false); assert.equal(a.shown, true); assert.equal(document.activeElement, parent);
a.hide(); assert.equal(document.activeElement, opener); assert.equal(parent.getAttribute('aria-hidden'), 'true');
a.destroy();
assert.deepEqual(seen, ['show', 'hide', 'destroy']);
console.log('BASELINE_DIALOG_OK aria-hidden lifecycle callbacks nested-escape focus-return');
console.log('LIMITATION simulated DOM; no real browser, screen reader, or requested live-status feature');
