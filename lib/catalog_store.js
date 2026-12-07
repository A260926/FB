// Regional catalog storage: locale chains, catalog maintenance and
// inheritance contract validation for Polyglot's catalog mode.
'use strict';

var hasOwn = require('hasown');

// Only language[-Script][-Region] is supported. Intl.Locale is used afterwards
// solely to canonicalize the case of the accepted shape.
var LOCALE_RE = /^([A-Za-z]{2,3})(?:-([A-Za-z]{4}))?(?:-([A-Za-z]{2}|[0-9]{3}))?$/;

var PLURAL_CATEGORIES = {
  zero: true,
  one: true,
  two: true,
  few: true,
  many: true,
  other: true
};

// "=0", "=1", "=12" ... no sign, no leading zero.
var EXACT_NUMBER_RE = /^=(0|[1-9][0-9]*)$/;

var TABLE_FIELDS = { $select: true, $plural: true, $forms: true };

function isPlainObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function isVariantTable(value) {
  return isPlainObject(value)
    && (hasOwn(value, '$select') || hasOwn(value, '$plural') || hasOwn(value, '$forms'));
}

function isInternalTable(value) {
  return isPlainObject(value) && Array.isArray(value.axes);
}

function normalizeLocale(locale) {
  if (typeof locale !== 'string' || !LOCALE_RE.test(locale)) {
    throw new RangeError(
      'Unsupported locale "' + locale + '": expected language[-Script][-Region]'
    );
  }
  var canonical;
  try {
    canonical = new Intl.Locale(locale).toString();
  } catch (error) {
    throw new RangeError('Unsupported locale "' + locale + '": ' + error.message);
  }
  if (!LOCALE_RE.test(canonical)) {
    throw new RangeError(
      'Unsupported locale "' + locale + '": expected language[-Script][-Region]'
    );
  }
  return canonical;
}

function appendLocale(chain, locale) {
  var parts = locale.split('-');
  while (parts.length) {
    var candidate = parts.join('-');
    if (chain.indexOf(candidate) === -1) {
      chain.push(candidate);
    }
    parts.pop();
  }
}

// Current locale and its parents, then the fallback locale and its parents.
// Duplicates keep their first (nearest) position.
function buildLocaleChain(locale, fallbackLocale) {
  var chain = [];
  appendLocale(chain, normalizeLocale(locale));
  if (fallbackLocale != null) {
    appendLocale(chain, normalizeLocale(fallbackLocale));
  }
  return chain;
}

function isPluralSegment(segment) {
  return PLURAL_CATEGORIES[segment] === true || EXACT_NUMBER_RE.test(segment);
}

// Validates a user-supplied variant table and returns a fresh internal copy:
// { axes: string[], plural: string, forms: { tuple: string|null } }.
function validateTable(table) {
  if (!isPlainObject(table)) {
    throw new TypeError('variant catalog entry must be an object');
  }
  var fields = Object.keys(table);
  for (var i = 0; i < fields.length; i += 1) {
    if (!TABLE_FIELDS[fields[i]]) {
      throw new Error('Unknown variant table field "' + fields[i] + '"');
    }
  }
  if (!hasOwn(table, '$select') || !hasOwn(table, '$plural') || !hasOwn(table, '$forms')) {
    throw new Error('variant table requires $select, $plural and $forms');
  }
  if (!Array.isArray(table.$select)) {
    throw new TypeError('$select must be an array of parameter names');
  }
  var axes = [];
  for (var j = 0; j < table.$select.length; j += 1) {
    var axis = table.$select[j];
    if (typeof axis !== 'string' || axis.length === 0) {
      throw new TypeError('$select must contain non-empty string parameter names');
    }
    if (axes.indexOf(axis) !== -1) {
      throw new Error('Duplicate $select axis "' + axis + '"');
    }
    axes.push(axis);
  }
  var plural = table.$plural;
  if (typeof plural !== 'string' || plural.length === 0) {
    throw new TypeError('$plural must be a non-empty parameter name');
  }
  if (axes.indexOf(plural) !== -1) {
    throw new Error('$plural "' + plural + '" must not also appear in $select');
  }
  if (!isPlainObject(table.$forms)) {
    throw new TypeError('$forms must be an object mapping tuples to strings');
  }
  var forms = {};
  var tuples = Object.keys(table.$forms);
  for (var k = 0; k < tuples.length; k += 1) {
    var tuple = tuples[k];
    var value = table.$forms[tuple];
    if (value !== null && typeof value !== 'string') {
      throw new TypeError('form value for "' + tuple + '" must be a string or null');
    }
    var segments = tuple.split('|');
    if (segments.length !== axes.length + 1) {
      throw new RangeError(
        'Invalid tuple "' + tuple + '": expected ' + (axes.length + 1) + ' segments'
      );
    }
    for (var s = 0; s < axes.length; s += 1) {
      if (segments[s] === '') {
        throw new RangeError('Invalid tuple "' + tuple + '": empty axis segment');
      }
    }
    if (!isPluralSegment(segments[axes.length])) {
      throw new RangeError('Invalid tuple "' + tuple + '": unknown plural selector');
    }
    forms[tuple] = value;
  }
  return { axes: axes, plural: plural, forms: forms };
}

function cloneTable(table) {
  return {
    axes: table.axes.slice(),
    plural: table.plural,
    forms: Object.keys(table.forms).reduce(function (copy, tuple) {
      copy[tuple] = table.forms[tuple];
      return copy;
    }, {})
  };
}

// Null form entries mean "delete this local tuple" and are only meaningful
// while merging through extend. Construction and replace take complete
// catalogs, so a null there is an input error.
function assertNoNullForms(table, context) {
  Object.keys(table.forms).forEach(function (tuple) {
    if (table.forms[tuple] === null) {
      throw new TypeError(
        'null form for tuple "' + tuple + '" is only allowed when extending ' + context
      );
    }
  });
}

function contractEqual(a, b) {
  if (a.plural !== b.plural || a.axes.length !== b.axes.length) {
    return false;
  }
  for (var i = 0; i < a.axes.length; i += 1) {
    if (a.axes[i] !== b.axes[i]) {
      return false;
    }
  }
  return true;
}

// Flattens nested phrase objects exactly like legacy Polyglot.extend, while
// variant tables stay leaves. Output values are strings, null or internal
// tables.
function flattenPhrases(phrases, prefix, out) {
  if (!isPlainObject(phrases)) {
    throw new TypeError('phrases must be an object');
  }
  Object.keys(phrases).forEach(function (key) {
    var value = phrases[key];
    var prefixedKey = prefix ? prefix + '.' + key : key;
    if (isVariantTable(value)) {
      out[prefixedKey] = validateTable(value);
    } else if (isPlainObject(value)) {
      flattenPhrases(value, prefixedKey, out);
    } else if (typeof value === 'string' || value === null) {
      out[prefixedKey] = value;
    } else {
      throw new TypeError('phrase "' + prefixedKey + '" must be a string or object');
    }
  });
}

// Collects flattened keys for unset: variant tables are leaves, mirroring
// extend; phrase values themselves are irrelevant.
function flattenKeys(phrases, prefix, out) {
  if (!isPlainObject(phrases)) {
    throw new TypeError('phrases must be an object');
  }
  Object.keys(phrases).forEach(function (key) {
    var value = phrases[key];
    var prefixedKey = prefix ? prefix + '.' + key : key;
    if (isVariantTable(value)) {
      out.push(prefixedKey);
    } else if (isPlainObject(value)) {
      flattenKeys(value, prefixedKey, out);
    } else {
      out.push(prefixedKey);
    }
  });
}

function cloneState(catalogs) {
  var copy = {};
  Object.keys(catalogs).forEach(function (locale) {
    var source = catalogs[locale];
    var bucket = {};
    Object.keys(source).forEach(function (key) {
      bucket[key] = isInternalTable(source[key])
        ? cloneTable(source[key])
        : source[key];
    });
    copy[locale] = bucket;
  });
  return copy;
}

// Walks a locale chain for one message key. A nearest plain string is used
// directly. When the nearest entry is a table, same-named tables are merged
// (nearer tuples win) until a farther plain string stops the walk.
function collectMessage(catalogs, chain, key) {
  var tables = null;
  for (var i = 0; i < chain.length; i += 1) {
    var bucket = catalogs[chain[i]];
    if (!bucket || !hasOwn(bucket, key)) {
      continue;
    }
    var entry = bucket[key];
    if (typeof entry === 'string') {
      if (!tables) {
        return { kind: 'string', value: entry };
      }
      break;
    }
    if (!tables) {
      tables = [];
    }
    tables.push(entry);
  }
  if (!tables) {
    return null;
  }
  var first = tables[0];
  for (var t = 1; t < tables.length; t += 1) {
    if (!contractEqual(first, tables[t])) {
      throw new Error(
        'Variant contract mismatch for key "' + key + '": axes ['
        + tables[t].axes.join(', ') + '] / plural "' + tables[t].plural
        + '" cannot inherit axes [' + first.axes.join(', ') + '] / plural "'
        + first.plural + '"'
      );
    }
  }
  var forms = {};
  for (var d = 0; d < tables.length; d += 1) {
    var tableForms = tables[d].forms;
    Object.keys(tableForms).forEach(function (tuple) {
      if (!hasOwn(forms, tuple)) {
        forms[tuple] = tableForms[tuple];
      }
    });
  }
  return { kind: 'table', axes: first.axes, plural: first.plural, forms: forms };
}

// Validates every inheritance relationship reachable from any stored locale,
// so parent updates and removed string barriers surface errors immediately.
function validateAll(catalogs, fallbackLocale) {
  Object.keys(catalogs).forEach(function (locale) {
    var chain = buildLocaleChain(locale, fallbackLocale);
    var bucket = catalogs[locale];
    Object.keys(bucket).forEach(function (key) {
      collectMessage(catalogs, chain, key);
    });
  });
}

function createCatalogStore(options) {
  var opts = options || {};
  var fallbackLocale = opts.fallbackLocale == null
    ? null
    : normalizeLocale(opts.fallbackLocale);
  var catalogs = {};

  if (opts.catalogs != null) {
    if (!isPlainObject(opts.catalogs)) {
      throw new TypeError('catalogs must be an object keyed by locale');
    }
    Object.keys(opts.catalogs).forEach(function (rawLocale) {
      var locale = normalizeLocale(rawLocale);
      if (hasOwn(catalogs, locale)) {
        throw new RangeError('Duplicate catalog locale after normalization: ' + rawLocale);
      }
      var flat = {};
      flattenPhrases(opts.catalogs[rawLocale], null, flat);
      var bucket = {};
      Object.keys(flat).forEach(function (key) {
        var value = flat[key];
        if (value === null) {
          throw new TypeError('null is only allowed for individual $forms entries while extending');
        }
        if (isInternalTable(value)) {
          assertNoNullForms(value, 'catalog "' + rawLocale + '"');
          bucket[key] = cloneTable(value);
        } else {
          bucket[key] = value;
        }
      });
      catalogs[locale] = bucket;
    });
  }

  if (opts.phrases) {
    var initialLocale = normalizeLocale(opts.locale || 'en');
    var initialFlat = {};
    flattenPhrases(opts.phrases, null, initialFlat);
    var initialBucket = catalogs[initialLocale] || {};
    Object.keys(initialFlat).forEach(function (key) {
      var value = initialFlat[key];
      if (value === null) {
        throw new TypeError('null is only allowed for individual $forms entries while extending');
      }
      if (isInternalTable(value)) {
        assertNoNullForms(value, 'initial phrases');
        initialBucket[key] = cloneTable(value);
      } else {
        initialBucket[key] = value;
      }
    });
    catalogs[initialLocale] = initialBucket;
  }

  validateAll(catalogs, fallbackLocale);

  function commit(staged) {
    validateAll(staged, fallbackLocale);
    catalogs = staged;
  }

  function bucketFor(locale) {
    var loc = normalizeLocale(locale);
    if (!hasOwn(catalogs, loc)) {
      catalogs[loc] = {};
    }
    return loc;
  }

  function extend(locale, phrases, prefix) {
    var loc = bucketFor(locale);
    var flat = {};
    flattenPhrases(phrases, prefix, flat);
    var staged = cloneState(catalogs);
    var bucket = staged[loc];
    Object.keys(flat).forEach(function (key) {
      var incoming = flat[key];
      if (incoming === null) {
        throw new TypeError('null is only allowed for individual $forms entries');
      }
      if (typeof incoming === 'string') {
        bucket[key] = incoming;
        return;
      }
      var existing = bucket[key];
      if (isInternalTable(existing)) {
        if (!contractEqual(existing, incoming)) {
          throw new Error(
            'Variant contract mismatch when extending key "' + key + '" in locale "'
            + loc + '"'
          );
        }
        var merged = cloneTable(existing);
        Object.keys(incoming.forms).forEach(function (tuple) {
          if (incoming.forms[tuple] === null) {
            delete merged.forms[tuple];
          } else {
            merged.forms[tuple] = incoming.forms[tuple];
          }
        });
        bucket[key] = merged;
      } else {
        assertNoNullForms(incoming, 'new key "' + key + '" in locale "' + loc + '"');
        bucket[key] = cloneTable(incoming);
      }
    });
    commit(staged);
  }

  function unset(locale, phrases, prefix) {
    var loc = normalizeLocale(locale);
    if (!hasOwn(catalogs, loc)) {
      return;
    }
    var staged = cloneState(catalogs);
    var bucket = staged[loc];
    if (typeof phrases === 'string') {
      delete bucket[phrases];
    } else {
      var keys = [];
      flattenKeys(phrases, prefix, keys);
      keys.forEach(function (key) {
        delete bucket[key];
      });
    }
    commit(staged);
  }

  function replace(locale, phrases) {
    var loc = normalizeLocale(locale);
    var flat = {};
    flattenPhrases(phrases, null, flat);
    var staged = cloneState(catalogs);
    var bucket = {};
    Object.keys(flat).forEach(function (key) {
      var value = flat[key];
      if (value === null) {
        throw new TypeError('null is only allowed for individual $forms entries while extending');
      }
      if (isInternalTable(value)) {
        assertNoNullForms(value, 'replaced locale "' + loc + '"');
        bucket[key] = cloneTable(value);
      } else {
        bucket[key] = value;
      }
    });
    staged[loc] = bucket;
    commit(staged);
  }

  function clear(locale) {
    var loc = normalizeLocale(locale);
    var staged = cloneState(catalogs);
    delete staged[loc];
    commit(staged);
  }

  function resolve(key, locale) {
    var chain = buildLocaleChain(locale, fallbackLocale);
    return collectMessage(catalogs, chain, key);
  }

  function has(key, locale) {
    var resolved = resolve(key, locale);
    if (!resolved) {
      return false;
    }
    if (resolved.kind === 'string') {
      return true;
    }
    return Object.keys(resolved.forms).length > 0;
  }

  return {
    normalizeLocale: normalizeLocale,
    buildLocaleChain: function (locale) {
      return buildLocaleChain(locale, fallbackLocale);
    },
    extend: extend,
    unset: unset,
    replace: replace,
    clear: clear,
    resolve: resolve,
    has: has
  };
}

module.exports = {
  createCatalogStore: createCatalogStore,
  normalizeLocale: normalizeLocale,
  buildLocaleChain: buildLocaleChain,
  validateTable: validateTable,
  isVariantTable: isVariantTable
};
