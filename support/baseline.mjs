import { createRequire } from 'node:module';
import assert from 'node:assert/strict';

const require = createRequire(new URL('./tools/package.json', import.meta.url));
const { JSDOM } = require('jsdom');
const dom = new JSDOM('<!doctype html><button id="outside">Outside</button><pre id="result" data-status="running"></pre>', { url: 'https://app.invalid/', pretendToBeVisual: true });
const { window } = dom;
// Only layout and scrolling are absent in jsdom. No input, rendering or lifecycle logic is replaced.
window.scrollTo = () => {};
window.HTMLElement.prototype.getClientRects = function () {
  return this.isConnected && this.style.display !== 'none' ? [{ width: 100, height: 20 }] : [];
};
for (const key of ['window', 'document', 'navigator', 'location', 'Element', 'HTMLElement', 'HTMLInputElement', 'HTMLTextAreaElement', 'HTMLSelectElement', 'HTMLVideoElement', 'HTMLImageElement', 'HTMLAudioElement', 'HTMLFormElement', 'HTMLMediaElement', 'CustomEvent', 'InputEvent', 'Event', 'Node', 'DOMParser', 'MutationObserver', 'ShadowRoot', 'File']) {
  Object.defineProperty(globalThis, key, { value: key === 'window' ? window : window[key], configurable: true, writable: true });
}
globalThis.getComputedStyle = window.getComputedStyle.bind(window);
try {
  await import('./baseline.js');
  const result = document.querySelector('#result');
  assert.equal(result.dataset.status, 'pass', result.textContent);
  console.log(result.textContent);
} finally {
  window.close();
}
