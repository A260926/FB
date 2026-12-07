export function assert(value, message='assertion failed') { if(!value) throw Error(message); }
export function equal(actual, expected, message='values differ') {
  if(!Object.is(actual,expected)) throw Error(message+': '+JSON.stringify(actual)+' !== '+JSON.stringify(expected));
}
export const delay = ms => new Promise(resolve=>setTimeout(resolve,ms));
