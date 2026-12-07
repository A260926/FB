import { parseHTML, Event } from '../vendor/linkedom/worker.mjs';
export function createDOM() {
  const {document, window} = parseHTML('<html><head></head><body><main id="app"></main><aside id="remote"></aside></body></html>');
  globalThis.document = document;
  globalThis.window = window;
  return {document, window, Event, app:document.querySelector('#app'), remote:document.querySelector('#remote')};
}
