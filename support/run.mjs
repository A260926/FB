// This CSSOM double records source-generated rules; it does not compute style.
import assert from 'node:assert/strict';
class SheetDouble {
  cssRules = [];
  insertRule(cssText, index = 0) { this.cssRules.splice(index, 0, { cssText }); return index; }
}
globalThis.CSSStyleSheet = SheetDouble;
globalThis.document = { adoptedStyleSheets: [] };
const methods = await import('../src/template/methods.js');
const layout = await import('../src/template/layout.js');
const template = {};
assert.equal(methods.style.call(template, 'div { color: red }'), template);
methods.css.call(template, ['div { padding: ', 'px }'], 12);
assert.deepEqual(template.styleSheets, ['div { color: red }', 'div { padding: 12px }']);
const root = { adoptedStyleSheets: [new SheetDouble()] };
const external = root.adoptedStyleSheets[0];
const target = { getRootNode: () => root };
layout.inject(target); layout.inject(target);
assert.equal(root.adoptedStyleSheets.length, 2);
assert.equal(root.adoptedStyleSheets[0], external);
const sheet = root.adoptedStyleSheets[1];
assert.equal(sheet.cssRules.length, 1);
assert.equal(sheet.cssRules[0].cssText, ':host([hidden]) { display: none; }');
const cls = layout.insertRule({}, '', 'row grow:2', true);
assert.equal(sheet.cssRules.length, 3);
const rules = sheet.cssRules.map(r => r.cssText.replaceAll(cls, 'CLASS'));
assert.equal(rules.filter(r => r.includes('display: flex;')).length, 2);
assert.equal(rules.filter(r => r.includes('flex-grow: 2;')).length, 2);
const secondRoot = { adoptedStyleSheets: [] };
layout.inject({ getRootNode: () => secondRoot });
assert.equal(secondRoot.adoptedStyleSheets[0], sheet);
console.log('BASELINE_OK ' + JSON.stringify({ styleSources: template.styleSheets,
  injectedSheets: root.adoptedStyleSheets.length, externalIdentityPreserved: true,
  generatedRules: rules, sameGlobalSheetForSecondRoot: true, browserCSSOM: false }));
