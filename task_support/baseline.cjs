'use strict';
const assert = require('node:assert/strict');
const Polyglot = require('../index.js');
const warnings = [];
const p = new Polyglot({locale: 'en', warn: text => warnings.push(text), phrases: {
  ui: {hello: 'Hi %{name}'}, items: 'one item |||| %{smart_count} items'
}});
assert.equal(p.t('ui.hello', {name: 'Ada'}), 'Hi Ada');
assert.equal(p.t('items', 1), 'one item');
assert.equal(p.t('items', 0), '0 items');
assert.equal(p.t('items', {smart_count: 3}), '3 items');
p.locale('fr');
assert.equal(p.t('items', 0), 'one item');
console.log('BASELINE_FORMAT: nested phrases, interpolation, numeric shorthand and en/fr plural rules');
p.extend({ui: {bye: 'Bye %{name}'}});
assert.equal(p.t('ui.bye', {name: 'Ada'}), 'Bye Ada');
p.unset('ui.hello');
assert.equal(p.has('ui.hello'), false);
assert.equal(p.t('ui.hello', {_: 'Fallback %{name}', name: 'Ada'}), 'Fallback Ada');
p.replace({only: 'Only'});
assert.equal(p.has('ui.bye'), false);
assert.equal(p.t('only'), 'Only');
p.clear();
assert.equal(p.has('only'), false);
assert.equal(p.t('missing'), 'missing');
assert.equal(warnings.length, 1);
console.log('BASELINE_MUTATIONS: extend/unset/replace/clear and missing-key default');
const custom = new Polyglot({phrases: {hello: 'Hello {{name}}'}, interpolation: {prefix: '{{', suffix: '}}'}});
assert.equal(custom.t('hello', {name: 'Ada'}), 'Hello Ada');
assert.equal(Polyglot.transformPhrase('one |||| %{smart_count}', 4, 'en'), '4');
console.log('BASELINE_COMPAT: custom interpolation and static transformPhrase');
if (typeof Polyglot.prototype.extendLocale === 'function') {
  console.log('BASELINE_GAP: regional catalog API now present; target checks must verify behavior');
} else {
  const form = {$select: ['gender'], $plural: 'count', $forms: {'*|other': '%{count} items'}};
  const ignored = new Polyglot({locale: 'en', catalogs: {en: {notice: form}}, warn() {}});
  assert.equal(ignored.t('notice', {gender: 'female', count: 2}), 'notice');
  const flattened = new Polyglot({phrases: {notice: form}, warn() {}});
  assert.equal(flattened.has('notice'), false);
  assert.equal(flattened.has('notice.$forms.*|other'), true);
  assert.equal(flattened.t('notice', {gender: 'female', count: 2}), 'notice');
  console.log('BASELINE_GAP: catalog ignored and forms flattened; no regional catalog mutation API');
}
console.log('BASELINE_OK');
