'use strict';
const assert = require('node:assert/strict');
class FixtureElement extends EventTarget {
  constructor(tag = 'div') { super(); Object.assign(this, { nodeName: tag.toUpperCase(), value: '', type: 'text', className: '', style: {}, children: [], innerHTML: '', parentNode: null }); }
  appendChild(el) { this.children.push(el); el.parentNode = this; return el; }
  insertBefore(el) { return this.appendChild(el); }
  removeChild(el) { this.children.splice(this.children.indexOf(el), 1); el.parentNode = null; }
  setAttribute(name, value) { this[name] = String(value); }
}
const document = new EventTarget();
document.body = new FixtureElement('body');
document.createElement = tag => new FixtureElement(tag);
document.createEvent = () => { const e = new Event('change', { bubbles: true }); e.initEvent = () => {}; return e; };
global.window = { document, addEventListener() {}, setTimeout };
const Pikaday = require('../pikaday.js');
const ymd = d => d ? [d.getFullYear(), String(d.getMonth()+1).padStart(2, '0'), String(d.getDate()).padStart(2, '0')].join('-') : '';
const field = new FixtureElement('input'); document.body.appendChild(field);
let changes = 0; const selected = [];
field.addEventListener('change', () => changes++);
const picker = new Pikaday({ field, bound: false, keyboardInput: true, defaultDate: new Date(2024,0,10), setDefaultDate: true,
  minDate: new Date(2024,0,10), maxDate: new Date(2024,2,31),
  toString: d => ymd(d), parse: () => new Date(2024,1,29),
  onSelect(date) { assert.equal(field.value, ymd(date)); assert.equal(ymd(this.getDate()), ymd(date)); selected.push(ymd(date)); }
});
assert.equal(field.value, '2024-01-10');
picker.setDate(new Date(2024,1,29,15));
assert.equal(field.value, '2024-02-29');
assert.equal(picker.getDate().getHours(), 0);
assert.match(picker.el.innerHTML, /is-selected/);
const copy = picker.getDate(); copy.setDate(1);
assert.equal(ymd(picker.getDate()), '2024-02-29');
console.log('SET_DATE_PRODUCTION selected=2024-02-29 normalized_midnight=true copy_isolated=true');
picker._onKeyChange({ keyCode: 39 });
assert.equal(field.value, '2024-03-01');
console.log('CURRENT_KEYBOARD ArrowRight=2024-03-01');
field.value = 'legacy parse callback'; field.dispatchEvent(new Event('change'));
assert.equal(field.value, '2024-02-29');
assert.equal(ymd(picker.getDate()), '2024-02-29');
console.log('INPUT_PARSE_PRODUCTION callback_date=2024-02-29');
picker.setDate(new Date(2024,0,1));
assert.equal(field.value, '2024-01-10');
assert.equal(selected.at(-1), '2024-01-10');
console.log('CURRENT_RANGE clamp=2024-01-10');
picker.clear(); assert.equal(picker.getDate(), null); assert.equal(field.value, '');
picker.destroy(); assert.equal(picker.el.parentNode, null);
assert.ok(changes >= 5);
console.log('BASELINE_PASS public_api_input_keyboard_render');
