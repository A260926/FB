const { test } = require('node:test');
const assert = require('node:assert/strict');
const { createForm } = require('../.build/index.js');
const settle = async () => { for (let i = 0; i < 12; i++) await Promise.resolve(); };
function deferred() { let resolve; const promise = new Promise(r => resolve = r); return { promise, resolve }; }

test('sync dependency selection and submit preserve published state', async () => {
  const submitted = [];
  let checks = 0;
  const snapshots = [];
  const form = createForm({ onSubmit: values => { submitted.push({ ...values }); }, initialValues: { password: 'ab', confirm: 'ab' } });
  form.registerField('password', () => {}, { value: true }, { validateFields: ['confirm'] });
  form.registerField('confirm', s => snapshots.push({ ...s }), { value: true, error: true }, {
    validateFields: [], getValidator: () => (value, values) => { checks++; return value === values.password ? undefined : 'mismatch'; }
  });
  const before = checks;
  form.change('password', 'cd');
  assert.equal(checks, before + 1);
  assert.equal(form.getFieldState('confirm').error, 'mismatch');
  assert.equal(snapshots.at(-1).error, 'mismatch');
  form.change('confirm', 'cd');
  assert.equal(form.getState().valid, true);
  await form.submit();
  assert.deepEqual(submitted, [{ password: 'cd', confirm: 'cd' }]);
  console.log('OBS sync dependency=confirm mismatch cleared; submit password=cd confirm=cd count=1');
});

test('sequential deferred validation publishes error and clears validating', async () => {
  let pending;
  const form = createForm({ onSubmit() {}, initialValues: { name: '' } });
  const seen = [];
  form.registerField('name', s => seen.push({ ...s }), { value: true, error: true, validating: true }, {
    validateFields: [], getValidator: () => value => {
      if (!value) return undefined;
      pending = deferred(); return pending.promise;
    }
  });
  form.change('name', 'used');
  assert.equal(form.getFieldState('name').validating, true);
  pending.resolve('taken');
  await settle();
  assert.equal(form.getFieldState('name').error, 'taken');
  assert.equal(form.getState().validating, false);
  form.change('name', 'free');
  pending.resolve(undefined);
  await settle();
  assert.equal(form.getFieldState('name').error, undefined);
  assert.equal(form.getState().valid, true);
  assert.equal(seen.at(-1).validating, false);
  console.log('OBS async name=used error=taken; name=free valid=true validating=false');
});
