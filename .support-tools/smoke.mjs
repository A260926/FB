import assert from 'node:assert/strict';
import { Window } from 'happy-dom';
const window = new Window();
for (const name of ['window', 'document', 'navigator', 'Element', 'HTMLElement', 'HTMLInputElement', 'Node', 'CustomEvent', 'Event', 'KeyboardEvent', 'WheelEvent']) {
  Object.defineProperty(globalThis, name, { configurable: true, value: name === 'window' ? window : window[name] });
}
const { default: AutoNumeric } = await import('../src/main.js');
const input = document.createElement('input');
document.body.append(input);
input.value = '6789.02';
const control = new AutoNumeric(input, {digitGroupSeparator: ',', decimalCharacter: '.', currencySymbol: '$', currencySymbolPlacement: 'p'});
assert.equal(control.getNumericString(), '6789.02');
assert.equal(control.getFormatted(), '$6,789.02');
control.update({digitGroupSeparator: '.', decimalCharacter: ',', currencySymbol: ' €', currencySymbolPlacement: 's'});
assert.equal(control.getFormatted(), '6.789,02 €');
assert.equal(control.getNumericString(), '6789.02');
assert.equal(AutoNumeric.format('12345.67', {digitGroupSeparator: '.', decimalCharacter: ','}), '12.345,67');
control.update({wheelStep:'0.25', wheelOn:'hover'});
control.set('0.42');
input.dispatchEvent(new window.WheelEvent('wheel', {deltaY:-100, bubbles:true, cancelable:true}));
assert.equal(control.getNumericString(), '0.67');
assert.equal(AutoNumeric.format('9007199254740992.01', {maximumValue:'99999999999999999999', decimalPlaces:2, digitGroupSeparator:','}), '9,007,199,254,740,992.01');
console.log('PASS upstream initialization, existing update, fixed wheel delta and string formatting');
console.log(JSON.stringify({raw: control.getNumericString(), formatted: control.getFormatted()}));
control.remove();
await window.happyDOM.close();
