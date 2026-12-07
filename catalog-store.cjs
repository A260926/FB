'use strict';

// Catalog store for Polyglot.
//
// This module is deliberately free of Node-only APIs: tools/bundle.cjs embeds
// it in the browser bundle. `transformPhrase` is injected by index.js so the
// source-locale plural and interpolation rules stay exactly the ones Polyglot
// already implements.

var hasOwn = Object.prototype.hasOwnProperty;

// language[-Script][-Region], already canonicalized by Intl.getCanonicalLocales.
var canonicalLocalePattern = /^[A-Za-z]{2,3}(?:-[A-Za-z]{4})?(?:-[A-Za-z]{2}|-[0-9]{3})?$/;

function localeError(value, label) {
  return new TypeError(
    (label || 'locale') +
      ' must be a language[-Script][-Region] locale, got ' +
      (typeof value === 'string' ? JSON.stringify(value) : String(value)
    )
  );
}

function canonicalLocale(value, label) {
  if (typeof value !== 'string' || value === '') {
    throw localeError(value, label);
  }
  var canonical;
  try {
    canonical = Intl.getCanonicalLocales(value)[0];
  } catch (error) {
    throw localeError(value, label);
  }
  if (typeof canonical !== 'string' || !canonicalLocalePattern.test(canonical)) {
    throw localeError(value, label);
  }
  return canonical;
}

function requireCanonicalLocale(value, label) {
  var canonical = canonicalLocale(value, label);
  if (canonical !== value) {
    throw localeError(value, label + ' must already be canonical');
  }
  return canonical;
}

function isDictionary(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

// Mirrors Polyglot's own dot-path expansion: nested plain objects are walked,
// string leaves become `a.b.c` keys. Empty strings are valid phrases. Only
// own enumerable properties are read, so prototypes never leak into a catalog.
function flattenDictionary(dictionary, label, target) {
  if (!isDictionary(dictionary)) {
    throw new TypeError(label + ' must be a nested string dictionary');
  }
  var keys = Object.keys(dictionary);
  for (var i = 0; i < keys.length; i += 1) {
    var key = keys[i];
    var value = dictionary[key];
    if (typeof value === 'string') {
      target.set(key, value);
    } else if (isDictionary(value)) {
      var nested = new Map();
      flattenDictionary(value, label + '.' + key, nested);
      var nestedKeys = Array.from(nested.keys());
      for (var j = 0; j < nestedKeys.length; j += 1) {
        target.set(key + '.' + nestedKeys[j], nested.get(nestedKeys[j]));
      }
    } else {
      throw new TypeError(
        label + '.' + key + ' must be a string or a nested string dictionary'
      );
    }
  }
  return target;
}

// Flat `key -> phrase` map for one locale. Copying happens here, once: later
// mutations of the caller's objects cannot reach any version of the store.
function copyLocalePhrases(phrases, label) {
  var flat = new Map();
  flattenDictionary(phrases, label, flat);
  return flat;
}

function copyCatalogs(catalogs) {
  if (!isDictionary(catalogs)) {
    throw new TypeError('catalogs must be a locale to nested-string-dictionary object');
  }
  var locales = new Map();
  var keys = Object.keys(catalogs);
  for (var i = 0; i < keys.length; i += 1) {
    var canonical = canonicalLocale(keys[i], 'catalog locale');
    locales.set(canonical, copyLocalePhrases(catalogs[keys[i]], 'catalogs.' + keys[i]));
  }
  return locales;
}

// Request locale, then its parents; then the fallback locale, then its parents.
// Dedupe while preserving order.
function lookupChain(requestLocale, fallbackLocale) {
  var chain = [];
  var seen = new Map();
  function append(locale) {
    var parts = locale.split('-');
    while (parts.length > 0) {
      var candidate = parts.join('-');
      if (!seen.has(candidate)) {
        seen.set(candidate, true);
        chain.push(candidate);
      }
      parts.pop();
    }
  }
  append(requestLocale);
  append(fallbackLocale);
  return chain;
}

// JSON text that is safe to embed in a <script type="application/json"> block:
// `<` is escaped so `</script>` can never close the block, and the two line
// separators are escaped because they are valid JS line terminators.
function serializeForScript(value) {
  var backslash = String.fromCharCode(92);
  var escapeHex = function (code) {
    return backslash + 'u' + code;
  };
  return JSON.stringify(value)
    .replace(/</g, escapeHex('003c'))
    .replace(new RegExp(String.fromCharCode(0x2028), 'g'), escapeHex('2028'))
    .replace(new RegExp(String.fromCharCode(0x2029), 'g'), escapeHex('2029'));
}

function createView(transformPhrase, locale, revision, lookup) {
  var used = new Map();

  function t(key, substitutions) {
    var match = lookup(key);
    if (!match) {
      throw new Error('Missing translation for key: "' + key + '"');
    }
    // Pluralization/interpolation use the locale the phrase came from, never
    // the request locale.
    var result = transformPhrase(match.phrase, substitutions, match.locale);
    // Only successful `t` calls are recorded; repeated keys collapse in Map.
    used.set(key, { locale: match.locale, phrase: match.phrase });
    return result;
  }

  function has(key) {
    return lookup(key) !== undefined;
  }

  function serializeUsed() {
    var messages = Object.create(null);
    used.forEach(function (source, key) {
      messages[key] = { locale: source.locale, phrase: source.phrase };
    });
    return serializeForScript({
      version: 1,
      locale: locale,
      revision: revision,
      messages: messages
    });
  }

  return Object.freeze({ t: t, has: has, serializeUsed: serializeUsed });
}

function createCatalogStore(transformPhrase, options) {
  if (!isDictionary(options)) {
    throw new TypeError('createCatalogStore expects {catalogs, fallbackLocale}');
  }
  var fallbackLocale = canonicalLocale(options.fallbackLocale, 'fallbackLocale');
  var state = {
    locales: copyCatalogs(options.catalogs),
    revision: 1
  };

  function open(locale) {
    var requestLocale = canonicalLocale(locale, 'locale');
    // Pin the whole directory version, not just the requested locale.
    var snapshot = state;
    var chain = lookupChain(requestLocale, fallbackLocale);

    function lookup(key) {
      if (typeof key !== 'string') {
        return undefined;
      }
      for (var i = 0; i < chain.length; i += 1) {
        var phrases = snapshot.locales.get(chain[i]);
        if (phrases && phrases.has(key)) {
          return { locale: chain[i], phrase: phrases.get(key) };
        }
      }
      return undefined;
    }

    return createView(transformPhrase, requestLocale, snapshot.revision, lookup);
  }

  function replaceLocale(locale, phrases) {
    // canonicalLocale rejects malformed locales and canonicalizes accepted ones
    // (e.g. "EN-us" -> "en-US"), matching how catalog keys were stored.
    var canonical = canonicalLocale(locale, 'locale');
    // Validate and copy completely before touching any state: failures leave
    // content and revision untouched.
    var flat = copyLocalePhrases(phrases, 'phrases');
    var locales = new Map(state.locales);
    locales.set(canonical, flat);
    state = { locales: locales, revision: state.revision + 1 };
  }

  return Object.freeze({ open: open, replaceLocale: replaceLocale });
}

function hydrate(transformPhrase, packet) {
  if (!isDictionary(packet)) {
    throw new TypeError('hydrate expects a parsed capsule object');
  }
  if (!hasOwn.call(packet, 'version') || packet.version !== 1) {
    throw new TypeError('hydrate expects capsule version 1');
  }
  if (!hasOwn.call(packet, 'locale')) {
    throw new TypeError('capsule is missing locale');
  }
  var locale = requireCanonicalLocale(packet.locale, 'capsule locale');
  if (!Number.isInteger(packet.revision) || packet.revision <= 0) {
    throw new TypeError('capsule revision must be a positive integer');
  }
  if (!isDictionary(packet.messages)) {
    throw new TypeError('capsule messages must be an object');
  }

  var capsule = new Map();
  var keys = Object.keys(packet.messages);
  for (var i = 0; i < keys.length; i += 1) {
    var key = keys[i];
    var entry = packet.messages[key];
    if (!isDictionary(entry)) {
      throw new TypeError('capsule message "' + key + '" must be an object');
    }
    if (!hasOwn.call(entry, 'locale') || !hasOwn.call(entry, 'phrase')) {
      throw new TypeError('capsule message "' + key + '" needs locale and phrase');
    }
    if (typeof entry.phrase !== 'string') {
      throw new TypeError('capsule message "' + key + '" phrase must be a string');
    }
    var sourceLocale = requireCanonicalLocale(
      entry.locale,
      'capsule message locale'
    );
    capsule.set(key, { locale: sourceLocale, phrase: entry.phrase });
  }

  function lookup(key) {
    if (typeof key !== 'string' || !capsule.has(key)) {
      return undefined;
    }
    var source = capsule.get(key);
    return { locale: source.locale, phrase: source.phrase };
  }

  return createView(transformPhrase, locale, packet.revision, lookup);
}

module.exports = {
  createCatalogStore: createCatalogStore,
  hydrate: hydrate
};
