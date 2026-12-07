import assert from 'node:assert/strict';
import { Window } from 'happy-dom';
const window = new Window();
for (const name of ['window', 'document', 'navigator', 'HTMLElement', 'Element', 'Node', 'MutationObserver', 'Document', 'CSSStyleSheet', 'ShadowRoot', 'customElements']) {
  Object.defineProperty(globalThis, name, {configurable: true, value: name === 'window' ? window : window[name]});
}
document.documentElement.lang = 'en';
const { LitElement, html } = await import('lit');
const { LocalizeController, registerTranslation } = await import('../dist/index.js');
registerTranslation({$code:'en', $name:'English', $dir:'ltr', count:n => n === 1 ? 'one selected' : 'many selected'}, {$code:'de', $name:'Deutsch', $dir:'ltr', count:n => n === 1 ? 'eins gewählt' : 'mehrere gewählt'});
class CountBadge extends LitElement {
  localize = new LocalizeController(this);
  render() { return html`<span>${this.localize.term('count', 2)} | ${this.localize.number(1234.5)}</span>`; }
}
customElements.define('count-badge', CountBadge);
const badge = document.createElement('count-badge');
document.body.append(badge);
await badge.updateComplete;
assert.ok(badge.shadowRoot.textContent.includes('many selected | 1,234.5'));
badge.lang = 'de';
badge.requestUpdate();
await badge.updateComplete;
assert.ok(badge.shadowRoot.textContent.includes('mehrere gewählt | 1.234,5'));
assert.equal(badge.localize.term('count', 1), 'eins gewählt');
badge.remove();
console.log('PASS upstream Lit controller lifecycle, existing direct-host locale, function terms and number formatting');
console.log('en: many selected | 1,234.5; de: mehrere gewählt | 1.234,5');
await window.happyDOM.close();
