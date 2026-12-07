import test from 'node:test';
import assert from 'node:assert/strict';
import conformToMask from '../core/src/conformToMask.js';
import adjustCaretPosition from '../core/src/adjustCaretPosition.js';
import {convertMaskToPlaceholder} from '../core/src/utilities.js';
const mask = [/\d/, /\d/, '-', /\d/, /\d/, '-', /\d/, /\d/];
const placeholder = convertMaskToPlaceholder(mask);
function observe(rawValue, previousConformedValue, currentCaretPosition) {
  const config = {previousConformedValue, currentCaretPosition, placeholder, placeholderChar:'_', guide:true};
  const conformed = conformToMask(rawValue, mask, config);
  const caret = adjustCaretPosition({...config, previousPlaceholder:placeholder, rawValue, conformedValue:conformed.conformedValue});
  return {...conformed, caret};
}
test('single digit follows conformation through production caret adjustment', () => {
  const r = observe('1', '', 1);
  assert.equal(r.conformedValue, '1_-__-__'); assert.equal(r.caret, 1);
  console.log('OBS typing=1_-__-__;caret=1');
});
test('full paste crosses two literal separators', () => {
  const r = observe('123456', '', 6);
  assert.equal(r.conformedValue, '12-34-56'); assert.equal(r.caret, 8);
  console.log('OBS paste=12-34-56;caret=8');
});
test('rejected paste characters do not consume an editable slot', () => {
  const r = observe('12a3456', '', 7);
  assert.equal(r.conformedValue, '12-34-56'); assert.equal(r.meta.someCharsRejected, true); assert.equal(r.caret, 8);
  console.log('OBS filtered=12-34-56;rejected=true;caret=8');
});
test('ordinary final-digit deletion retains the preceding data', () => {
  const r = observe('12-34-5', '12-34-56', 7);
  assert.equal(r.conformedValue, '12-34-5_'); assert.equal(r.caret, 7);
  console.log('OBS deletion=12-34-5_;caret=7');
});
