'use strict';
const domino = require('../vendor/domino');
const window = domino.createWindow('<html><body></body></html>');
Object.assign(global, {window, document: window.document, Node: window.Node, HTMLElement: window.HTMLElement});
module.exports = {window, document: window.document};
// Domino defines Event methods as non-writable inherited properties. A browser
// allows Inferno's documented per-event extension, so provide own writable slots.
module.exports.makeEvent = function makeEvent(type, init = {}) {
  const event = new window.Event(type, init);
  Object.defineProperty(event, 'stopPropagation', {value: event.stopPropagation, writable: true, configurable: true});
  return new Proxy(event, {
    defineProperty(target, key, descriptor) {
      // The native browser dispatch algorithm does not assign through an own
      // JS currentTarget getter. Domino's JS dispatcher does; retain a setter
      // so its bookkeeping can finish without replacing Inferno's getter.
      if (key === 'currentTarget' && descriptor.get && !descriptor.set) {
        descriptor = {...descriptor, set() {}};
      }
      return Reflect.defineProperty(target, key, descriptor);
    }
  });
};
