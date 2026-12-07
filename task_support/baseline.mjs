import './loader.mjs';
import assert from 'node:assert/strict';
class FixtureInput extends EventTarget {
  constructor(name, value, type = 'text') {
    super(); Object.assign(this, { name, value, type, tagName: 'INPUT', nodeName: 'INPUT', disabled: false });
  }
}
globalThis.Element = FixtureInput;
globalThis.window = {};
const { default: A } = await import('../src/main.js');
const options = { digitGroupSeparator: '.', decimalCharacter: ',', currencySymbol: '€ ', showWarnings: false };
assert.equal(A.format('1234.56', options), '€ 1.234,56');
assert.equal(A.unformat('€ 1.234,56', options), '1234.56');
console.log('FORMAT_ROUNDTRIP raw=1234.56 display=€ 1.234,56');
const plain = new FixtureInput('amount', 'plain');
const numeric = new FixtureInput('amount', A.format('1234.56', options));
const file = new FixtureInput('attachment', 'ignored-by-current-serializer', 'file');
const disabled = new FixtureInput('amount', 'disabled'); disabled.disabled = true;
const unchecked = new FixtureInput('flag', 'off', 'checkbox'); unchecked.checked = false;
const multiple = { name: 'choices', type: 'select-multiple', disabled: false, options: [
  { selected: true, value: 'a' }, { selected: false, value: 'b' }, { selected: true, value: 'c' }
] };
const instance = Object.assign(Object.create(A.prototype), {
  domElement: numeric, rawValue: '1234.56', settings: { ...A.getDefaultConfig(), ...options },
  isInputElement: true, initialValue: '1234.56', historyTable: [], historyTableIndex: -1
});
A._addToGlobalList(instance);
const form = { nodeName: 'FORM', elements: [plain, numeric, file, disabled, unchecked, multiple] };
const original = numeric.value;
const entries = A._serializeNumericStringArray(form);
assert.deepEqual(entries, [ { name: 'amount', value: 'plain' }, { name: 'amount', value: '1234.56' },
  { name: 'choices', value: 'a' }, { name: 'choices', value: 'c' } ]);
assert.equal(numeric.value, original);
assert.equal(instance.rawValue, '1234.56');
console.log('SERIALIZE_PRODUCTION ' + JSON.stringify(entries));
console.log('SERIALIZE_LOCAL_LIMIT file_skipped=true native_FormData_unchecked=true');
A._removeFromGlobalList(instance);
assert.equal(A.isManagedByAutoNumeric(numeric), false);
console.log('BASELINE_PASS assertions=6');
