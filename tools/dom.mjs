import {JSDOM} from 'jsdom';
export const window = new JSDOM('<!doctype html><html><body></body></html>', {url:'http://localhost/', pretendToBeVisual:true}).window;
// JSDOM has no layout; this browser-only scroll side effect is outside state assertions.
window.HTMLElement.prototype.scrollIntoView ??= function() {}; 
for (const key of ['window','document','customElements','HTMLElement','Element','Node','Document','DocumentFragment','ShadowRoot','CSSStyleSheet','CustomEvent','Event','MouseEvent','KeyboardEvent','MutationObserver','navigator','getComputedStyle','requestAnimationFrame','cancelAnimationFrame']) {
  const value = key === 'window' ? window : window[key];
  Object.defineProperty(globalThis, key, {value: typeof value === 'function' && ['getComputedStyle','requestAnimationFrame','cancelAnimationFrame'].includes(key) ? value.bind(window) : value, writable:true, configurable:true});
}
export async function settle(element) {
  for (let n=0; n<4; n++) {
    await element.updateComplete;
    await Promise.resolve();
    for (const child of element.shadowRoot?.querySelectorAll('*') || []) {
      if (child.updateComplete) await child.updateComplete;
    }
  }
}
export function press(key, code, keyCode, extra={}) {
  document.dispatchEvent(new window.KeyboardEvent('keydown', {key, code, keyCode, which:keyCode, bubbles:true, composed:true, ...extra}));
  document.dispatchEvent(new window.KeyboardEvent('keyup', {key, code, keyCode, which:keyCode, bubbles:true, composed:true, ...extra}));
}
export async function input(palette, value) {
  const field=palette.shadowRoot.querySelector('ninja-header').shadowRoot.querySelector('input');
  field.value=value;
  field.dispatchEvent(new window.Event('input', {bubbles:true, composed:true}));
  await settle(palette);
}
export const rows = palette => [...palette.shadowRoot.querySelectorAll('ninja-action')];
export const selectedId = palette => rows(palette).find(row=>row.selected)?.action.id;
