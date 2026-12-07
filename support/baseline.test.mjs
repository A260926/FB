import test from 'node:test';
import assert from 'node:assert/strict';
import i18next from '../src/i18next.js';
async function instance() {
  const i = i18next.createInstance();
  await i.init({lng: 'en', fallbackLng: 'en', initImmediate: false, resources: {
    en: {translation: {
      price: 'Total {{amount, add, badge}}',
      items_one: '{{count}} item', items_other: '{{count}} items',
      items_compact_one: '{{count}} pc', items_compact_other: '{{count}} pcs',
      summary: 'Cart: $t(items, {"count": {{n}}, "context": "compact"})',
      delimiters: 'Hello [[name]]', regular: 'Hello {{name}}'
    }},
    fr: {translation: {regular: 'Bonjour {{name}}'}}
  }});
  i.services.formatter.add('add', value => value + 1);
  i.services.formatter.add('badge', value => `<b>${value}</b>`);
  return i;
}
test('typed formatter chain escapes its completed output', async () => {
  const i = await instance();
  const value = i.t('price', {amount: 4});
  assert.equal(value, 'Total &lt;b&gt;5&lt;/b&gt;');
  console.log('OBS chain=Total &lt;b&gt;5&lt;/b&gt;');
});
test('nested JSON count and context select the compact plural', async () => {
  const i = await instance();
  assert.equal(i.t('summary', {n: 2}), 'Cart: 2 pcs');
  console.log('OBS nested=Cart: 2 pcs');
});
test('missing French key resolves English singular and details', async () => {
  const i = await instance();
  const details = i.t('items', {lng: 'fr', count: 1, returnDetails: true});
  assert.equal(details.res, '1 item'); assert.equal(details.usedLng, 'en');
  console.log('OBS fallback=1 item;usedLng=en');
});
test('per-call delimiters reset before a later ordinary translation', async () => {
  const i = await instance();
  assert.equal(i.t('delimiters', {name: '<Ada>', interpolation: {prefix: '[[', suffix: ']]'}}), 'Hello &lt;Ada&gt;');
  assert.equal(i.t('regular', {name: '<Lin>'}), 'Hello &lt;Lin&gt;');
  console.log('OBS delimiters=isolated;syncType=' + typeof i.t('regular', {name: 'Ada'}));
  console.log('CAPABILITY tAsync=' + typeof i.tAsync);
});
