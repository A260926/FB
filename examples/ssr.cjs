'use strict';

// Example: real store -> real per-request view -> real renderSnapshot, then
// the real browser bundle and public/client.js continue the page from the
// capsule. Two requests are interleaved across a directory replacement to
// show that the in-flight page keeps its own version even though a newer one
// now exists.
const fs = require('node:fs');
const path = require('node:path');
const Polyglot = require('../index.js');
const catalogs = require('../fixtures/catalogs.json');
const { makeDocument, renderSnapshot } = require('../app/server.cjs');

const root = path.resolve(__dirname, '..');
const outFile = path.join(root, 'out', 'ssr-example.html');

function copy(value) {
  return JSON.parse(JSON.stringify(value));
}

const store = Polyglot.createCatalogStore({
  catalogs: copy(catalogs),
  fallbackLocale: 'en'
});

// Request A (ru-RU) starts rendering while the directory still holds the
// original phrases.
const requestA = store.open('ru-RU');
const snapshotA = renderSnapshot(requestA, 2);

// A directory replacement lands between request A and request B, and request
// B renders from the new version.
store.replaceLocale('fr', {
  greeting: 'Salut, %{name}',
  cart: '%{smart_count} panier |||| %{smart_count} paniers'
});
store.replaceLocale('en', {
  greeting: 'Hello, %{name}',
  cart: '%{smart_count} item |||| %{smart_count} items',
  files: '%{smart_count} file |||| %{smart_count} files'
});
const requestB = store.open('ru-RU');
const snapshotB = renderSnapshot(requestB, 5);

const revisions = {
  a: JSON.parse(snapshotA.capsule).revision,
  b: JSON.parse(snapshotB.capsule).revision
};
if (revisions.a !== 1 || revisions.b !== 3) {
  throw new Error('unexpected revisions ' + JSON.stringify(revisions));
}
// The page is request A's snapshot; the browser will continue from its
// capsule, not from the now-newer directory.
const capsuleA = JSON.parse(snapshotA.capsule);
const demo = '<output id="demo-result"></output><script>(function(){try{'
  + 'var files=document.querySelector("#files"),cart=document.querySelector("#cart");'
  + 'if(files.textContent!=="2 files"||cart.textContent!=="2 товара")throw Error("ssr initial "+files.textContent+"/"+cart.textContent);'
  + 'if(JSON.parse(pageTranslator.serializeUsed()).revision!==1)throw Error("client not on capsule revision");'
  + 'document.querySelector("#increment").click();'
  + 'if(document.querySelector("#files").textContent!=="3 files"||document.querySelector("#cart").textContent!=="3 товара")throw Error("after +1 "+document.querySelector("#files").textContent+"/"+document.querySelector("#cart").textContent);'
  + 'if(pageTranslator.t("cart",5)!=="5 товаров")throw Error("ru source plural 5: "+pageTranslator.t("cart",5));'
  + 'if(pageTranslator.t("files",5)!=="5 files")throw Error("en source plural 5: "+pageTranslator.t("files",5));'
  + 'if(pageTranslator.t("cart",2)!=="2 товара")throw Error("same key other count: "+pageTranslator.t("cart",2));'
  + 'document.querySelector("#demo-result").textContent="SNAPSHOT_DEMO_OK";'
  + '}catch(e){document.querySelector("#demo-result").textContent="FAIL "+e.message;}})();</script>';
const page = makeDocument(snapshotA.markup, { capsule: capsuleA, count: 2 }) + demo;
fs.mkdirSync(path.join(root, 'out'), { recursive: true });
fs.writeFileSync(outFile, page);
console.log('SSR_EXAMPLE_OK requestA=rev' + revisions.a + ' requestB=rev' + revisions.b + ' wrote ' + path.relative(root, outFile));
