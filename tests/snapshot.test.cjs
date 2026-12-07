'use strict';

const Polyglot = require('../index.js');
const catalogs = require('../fixtures/catalogs.json');

function copy(value) {
  return JSON.parse(JSON.stringify(value));
}

function makeStore(overrides) {
  const data = copy(catalogs);
  if (overrides) {
    for (const locale of Object.keys(overrides)) {
      data[locale] = overrides[locale];
    }
  }
  return { store: Polyglot.createCatalogStore({ catalogs: data, fallbackLocale: 'en' }), data };
}

function revisionOf(view) {
  return JSON.parse(view.serializeUsed()).revision;
}

// Two requests interleaved around a directory replacement: the in-flight view
// keeps the old version for both its first and second halves, another locale's
// in-flight view is untouched, and only a request opened after the replacement
// sees the new content.
function snapshotIsolation(assertions) {
  const { check, equal, throws } = assertions;
  const { store, data } = makeStore();
  const russianOld = store.open('ru-RU');
  equal(russianOld.t('cart', 2), '2 товара', 'pinned view renders first half');
  equal(revisionOf(russianOld), 1, 'initial revision');

  // Mutating the caller's input after store creation must not reach any view.
  data.en.files = 'caller mutated %{smart_count} file |||| caller mutated %{smart_count} files';
  equal(russianOld.t('files', 2), '2 files', 'store copied catalogs at creation');

  const frenchInFlight = store.open('fr');
  equal(frenchInFlight.t('cart', 2), '2 articles', 'other locale before replace');

  // A second request opens after the first half of the interleaved render.
  const replacement = { greeting: 'Salut, %{name}', cart: '%{smart_count} panier |||| %{smart_count} paniers' };
  store.replaceLocale('fr', replacement);
  equal(revisionOf(russianOld), 1, 'old view keeps its revision across replacement');
  equal(russianOld.t('cart', 5), '5 товаров', 'old view second half unchanged');
  equal(frenchInFlight.t('cart', 5), '5 articles', 'other in-flight view keeps old version');
  equal(frenchInFlight.t('greeting', { name: 'Mira' }), 'Bonjour, Mira', 'in-flight view keeps old greeting');
  // Mutating the replacement object afterwards is equally isolated.
  replacement.cart = 'hacked';

  const frenchFresh = store.open('fr');
  equal(frenchFresh.t('cart', 5), '5 paniers', 'new request sees replacement');
  equal(revisionOf(frenchFresh), 2, 'revision increments on success');

  // Failed replacement leaves content and revision untouched.
  throws(() => store.replaceLocale('ru', { cart: 42 }), 'invalid phrase rejected');
  const afterFailure = store.open('ru');
  equal(revisionOf(afterFailure), 2, 'failed replace does not bump revision');
  equal(afterFailure.t('cart', 5), '5 товаров', 'failed replace leaves content intact');
  throws(() => store.replaceLocale('not_a_locale', {}), 'invalid locale rejected');
  equal(revisionOf(store.open('en')), 2, 'invalid locale does not bump revision');

  // Views are read-only snapshots.
  check(Object.isFrozen(russianOld), 'view frozen');
  check(Object.isFrozen(store), 'store frozen');

  // A view keeps working from its snapshot even after an unrelated locale is
  // replaced; the shared revision moves but the pinned one does not.
  const pinned = store.open('en');
  store.replaceLocale('fr', { greeting: 'Salut, %{name}' });
  equal(JSON.parse(pinned.serializeUsed()).revision, 2, 'pinned view keeps the revision it opened with');
  equal(pinned.t('cart', 2), '2 items', 'pinned view content unchanged');
  equal(JSON.parse(store.open('fr').serializeUsed()).revision, 3, 'any replace bumps shared revision');

  // has() never records usage; serializeUsed is stable and never clears.
  equal(russianOld.has('unused'), true, 'has finds fallback key');
  equal(Object.keys(JSON.parse(russianOld.serializeUsed()).messages).sort(), ['cart', 'files'], 'has not collected');
  const once = russianOld.serializeUsed();
  russianOld.t('files', 3);
  russianOld.t('files', 9);
  equal(russianOld.serializeUsed(), once, 'repeated t not duplicated and serialize does not clear');
}

// Each key uses the plural/interpolation rules of the locale the phrase came
// from, not the request locale. ru-RU has cart from ru but files from en.
function sourcePlural(assertions) {
  const { check, equal, throws } = assertions;
  const { store } = makeStore();
  const view = store.open('ru-RU');

  // Catalog keys are canonicalized; lookup and capsule locales use canonical
  // forms even when the caller typed a differently-cased locale.
  const cased = Polyglot.createCatalogStore({
    catalogs: { 'EN-us': { greeting: 'Hello, %{name}' } },
    fallbackLocale: 'en-us'
  });
  equal(cased.open('EN-us').t('greeting', { name: 'Mira' }), 'Hello, Mira', 'canonical catalogs/fallback');
  equal(JSON.parse(cased.open('EN-us').serializeUsed()).locale, 'en-US', 'canonical request locale in capsule');

  equal(view.t('cart', 1), '1 товар', 'ru plural form 0');
  equal(view.t('cart', 2), '2 товара', 'ru plural form 1');
  equal(view.t('cart', 5), '5 товаров', 'ru plural form 2');
  equal(view.t('files', 5), '5 files', 'en fallback keeps en plural rules under a ru request');
  equal(view.t('files', 1), '1 file', 'en singular');
  equal(view.t('files', 0), '0 files', 'en zero');
  equal(view.t('greeting', { name: 'Mira' }), 'Привет, Mira', 'interpolation from ru source');
  // The static helper is unchanged: the caller-supplied locale governs.
  equal(Polyglot.transformPhrase('%{smart_count} товар |||| %{smart_count} товара |||| %{smart_count} товаров', 5, 'ru'), '5 товаров', 'transformPhrase static helper');
  equal(Polyglot.transformPhrase('%{smart_count} товар |||| %{smart_count} товара |||| %{smart_count} товаров', 5, 'en'), '5 товара', 'transformPhrase uses the locale it is given');

  // Parent walking: ru-UA falls back to ru, then en, and a region with its
  // own phrase wins over its parent.
  const nested = Polyglot.createCatalogStore({
    catalogs: {
      en: { greeting: 'Hello, %{name}', cart: '%{smart_count} item |||| %{smart_count} items' },
      de: { greeting: 'Hallo, %{name}', cart: '%{smart_count} Artikel |||| %{smart_count} Artikel' },
      'de-AT': { greeting: 'Servus, %{name}' }
    },
    fallbackLocale: 'en-US'
  });
  const austrian = nested.open('de-AT');
  equal(austrian.t('greeting', { name: 'Mira' }), 'Servus, Mira', 'most specific region wins');
  equal(austrian.t('cart', 5), '5 Artikel', 'parent language reached');
  const ruUA = store.open('ru-UA');
  equal(ruUA.t('cart', 5), '5 товаров', 'locale parent chain reaches ru');
  equal(ruUA.t('files', 5), '5 files', 'then fallback parent chain reaches en');

  // Missing keys throw; there is no `_` / onMissingKey escape hatch.
  throws(() => view.t('missing.key'), 'missing key throws');
  equal(view.has('missing.key'), false, 'has returns false for unknown key');
  equal(view.has('cart'), true, 'has returns true for known key');

  // Empty strings are valid phrases and get selected identically.
  const empty = Polyglot.createCatalogStore({
    catalogs: { en: { blank: '', nested: { leaf: 'leaf' } } },
    fallbackLocale: 'en'
  });
  equal(empty.open('en').t('blank'), '', 'empty string is a valid phrase');
  equal(empty.open('en').t('nested.leaf'), 'leaf', 'dot-path expansion preserved');

  // Store-level input validation.
  throws(() => Polyglot.createCatalogStore({ catalogs: {}, fallbackLocale: 'en_US' }), 'malformed fallback locale rejected');
  throws(() => Polyglot.createCatalogStore({ catalogs: [], fallbackLocale: 'en' }), 'non-dictionary catalogs rejected');
  throws(() => Polyglot.createCatalogStore({ catalogs: { en: { bad: 7 } }, fallbackLocale: 'en' }), 'non-string leaf rejected');
  throws(() => store.open('ru_RU'), 'malformed request locale rejected');
}

// Server-sent capsules carry raw phrases and source locales only; hydrate
// rebuilds the same read-only view and continues to pluralize from the
// original source language.
function capsuleReplay(assertions) {
  const { check, equal, throws } = assertions;
  const { store } = makeStore();
  const view = store.open('ru-RU');
  equal(view.t('greeting', { name: 'Mira' }), 'Привет, Mira', 'render greeting');
  equal(view.t('cart', 2), '2 товара', 'render cart at 2');
  equal(view.t('files', 2), '2 files', 'render files at 2');
  view.has('unused');

  const text = view.serializeUsed();
  const capsule = JSON.parse(text);
  equal(capsule.version, 1, 'capsule version');
  equal(capsule.locale, 'ru-RU', 'request locale recorded');
  equal(typeof capsule.revision, 'number', 'revision recorded');
  equal(Object.keys(capsule.messages).sort(), ['cart', 'files', 'greeting'], 'only t keys collected');
  equal(capsule.messages.cart.locale, 'ru', 'cart source ru');
  equal(capsule.messages.files.locale, 'en', 'files source en');
  equal(capsule.messages.greeting.phrase, 'Привет, %{name}', 'raw phrase, not interpolated');
  equal(typeof capsule.messages.files.phrase, 'string', 'raw plural phrase retained');

  // No whole catalog / rendered value leaks in.
  check(!text.includes('unused'), 'directory keys never serialized');
  check(!text.includes('Привет, Mira'), 'interpolated output never serialized');
  check(!text.includes('2 товара'), 'rendered plural never serialized');

  const restored = Polyglot.hydrate(capsule);
  equal(restored.t('cart', 5), '5 товаров', 'restored uses ru source plural for 5');
  equal(restored.t('files', 3), '3 files', 'restored keeps en source plural for 3');
  equal(restored.t('greeting', { name: 'Mira' }), 'Привет, Mira', 'restored interpolation');
  equal(JSON.parse(restored.serializeUsed()).revision, capsule.revision, 'revision preserved');
  equal(restored.has('unused'), false, 'only capsule keys readable');
  equal(restored.has('cart'), true, 'capsule key readable');
  throws(() => restored.t('unused'), 'key absent from capsule throws even if directory had it');
  throws(() => restored.t('missing.key'), 'unknown key throws');

  // Re-serializing only reports what this hydrated view actually translated,
  // and hydrating again yields an independent copy.
  const replayed = JSON.parse(restored.serializeUsed());
  equal(Object.keys(replayed.messages).sort(), ['cart', 'files', 'greeting'], 'replay serialized used keys');
  capsule.messages.cart.phrase = 'mutated by caller';
  equal(restored.t('cart', 5), '5 товаров', 'hydrate copied the packet');
  check(JSON.parse(restored.serializeUsed()).messages.cart.phrase.includes('товар'), 'mutated packet did not leak');

  // Embeddable JSON escaping: `<`, U+2028 and U+2029 are unicode-escaped
  // inside the returned string, yet JSON.parse restores the raw phrase.
  const tricky = Polyglot.createCatalogStore({
    catalogs: {
      en: {
        tag: '</script><b>%{name}</b>',
        sep: 'left' + String.fromCharCode(0x2028) + 'right' + String.fromCharCode(0x2029)
      }
    },
    fallbackLocale: 'en'
  }).open('en');
  equal(tricky.t('tag', { name: 'Mira' }), '</script><b>Mira</b>', 'tricky phrase renders');
  equal(tricky.t('sep'), 'left' + String.fromCharCode(0x2028) + 'right' + String.fromCharCode(0x2029), 'literal separators render');
  const trickyText = tricky.serializeUsed();
  check(!trickyText.includes('</'), '< escaped so script cannot close');
  check(!trickyText.includes(String.fromCharCode(0x2028)), 'U+2028 escaped');
  check(!trickyText.includes(String.fromCharCode(0x2029)), 'U+2029 escaped');
  const trickyAgain = Polyglot.hydrate(JSON.parse(trickyText));
  equal(trickyAgain.t('tag', { name: 'Mira' }), '</script><b>Mira</b>', 'escaped capsule round-trips');

  // Invalid packets are rejected.
  throws(() => Polyglot.hydrate({ version: 2, locale: 'en', revision: 1, messages: {} }), 'unknown version rejected');
  throws(() => Polyglot.hydrate({ version: 1, locale: 'en', revision: 0, messages: {} }), 'zero revision rejected');
  throws(() => Polyglot.hydrate({ version: 1, locale: 'EN', revision: 1, messages: {} }), 'non-canonical locale rejected');
  throws(() => Polyglot.hydrate({ version: 1, locale: 'en', revision: 1, messages: { x: { locale: 'en', phrase: 5 } } }), 'non-string phrase rejected');
  throws(() => Polyglot.hydrate({ version: 1, locale: 'en', revision: 1, messages: { x: { locale: 'en' } } }), 'missing phrase rejected');
}

module.exports = { snapshotIsolation, sourcePlural, capsuleReplay };
