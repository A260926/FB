import { JSDOM } from 'jsdom';
export function createBrowser() {
  const dom = new JSDOM('<!doctype html><html><head></head><body><main id="outlet"></main></body></html>', { url: 'http://localhost/' });
  for (const key of ['window', 'document', 'Node', 'Element', 'HTMLElement', 'DocumentFragment', 'CustomEvent', 'PopStateEvent', 'Event', 'MouseEvent', 'customElements', 'localStorage', 'location', 'navigator']) {
    Object.defineProperty(globalThis, key, { configurable: true, value: dom.window[key] });
  }
  globalThis.getComputedStyle = dom.window.getComputedStyle.bind(dom.window);
  localStorage.setItem('vaadin.statistics.optout', 'true');
  return dom;
}
