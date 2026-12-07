// Variant selection for catalog mode: validates the substitution parameters,
// classifies the count once with Intl.PluralRules and ranks matching tuples.
'use strict';

var hasOwn = require('hasown');

var EXACT_NUMBER_RE = /^=(0|[1-9][0-9]*)$/;
var PLURAL_CATEGORIES = { zero: true, one: true, two: true, few: true, many: true, other: true };

var pluralRulesCache = {};

function pluralRulesFor(locale) {
  if (!hasOwn(pluralRulesCache, locale)) {
    pluralRulesCache[locale] = new Intl.PluralRules(locale, { type: 'cardinal' });
  }
  return pluralRulesCache[locale];
}

// Throws unless every declared axis parameter is a non-empty string without
// "|" and the plural parameter is a finite non-negative number.
function validateParams(message, options) {
  if (options === null || typeof options !== 'object') {
    throw new TypeError('variant translation "' + message.plural + '" requires substitution parameters');
  }
  for (var i = 0; i < message.axes.length; i += 1) {
    var axis = message.axes[i];
    if (!hasOwn(options, axis)) {
      throw new Error('Missing variant axis parameter "' + axis + '"');
    }
    var value = options[axis];
    if (typeof value !== 'string' || value.length === 0 || value.indexOf('|') !== -1) {
      throw new TypeError(
        'Variant axis "' + axis + '" must be a non-empty string without "|"'
      );
    }
  }
  var plural = message.plural;
  if (!hasOwn(options, plural)) {
    throw new Error('Missing plural parameter "' + plural + '"');
  }
  var count = options[plural];
  if (typeof count !== 'number' || !Number.isFinite(count) || count < 0) {
    throw new TypeError('Plural parameter "' + plural + '" must be a finite non-negative number');
  }
}

// Returns { value, tuple } for the winning branch, or null when nothing
// matches. Throws on ambiguous tuples or invalid substitution parameters.
function selectVariant(message, options, key, locale) {
  validateParams(message, options);
  var count = options[message.plural];
  var category = pluralRulesFor(locale).select(count);
  var countLiteral = '=' + String(count);

  var best = null;
  var conflicts = [];

  Object.keys(message.forms).forEach(function (tuple) {
    var value = message.forms[tuple];
    if (value === null) {
      return;
    }
    var segments = tuple.split('|');
    var literals = 0;
    var matched = true;
    for (var i = 0; i < message.axes.length; i += 1) {
      var segment = segments[i];
      if (segment === '*') {
        continue;
      }
      literals += 1;
      if (segment !== options[message.axes[i]]) {
        matched = false;
        break;
      }
    }
    if (!matched) {
      return;
    }
    var pluralSegment = segments[message.axes.length];
    var pluralPriority;
    if (EXACT_NUMBER_RE.test(pluralSegment)) {
      if (pluralSegment !== countLiteral) {
        return;
      }
      pluralPriority = 0;
    } else if (!PLURAL_CATEGORIES[pluralSegment]) {
      return;
    } else if (pluralSegment === category) {
      pluralPriority = 1;
    } else if (pluralSegment === 'other') {
      pluralPriority = 2;
    } else {
      return;
    }

    if (!best
      || pluralPriority < best.pluralPriority
      || (pluralPriority === best.pluralPriority && literals > best.literals)) {
      best = { tuple: tuple, value: value, pluralPriority: pluralPriority, literals: literals };
      conflicts = [];
    } else if (pluralPriority === best.pluralPriority && literals === best.literals) {
      if (conflicts.indexOf(best.tuple) === -1) {
        conflicts.push(best.tuple);
      }
      conflicts.push(tuple);
    }
  });

  if (conflicts.length) {
    throw new Error(
      'Ambiguous variant match for key "' + key + '" in locale "' + locale
      + '": conflicting tuples ' + conflicts.join(', ')
    );
  }
  return best;
}

module.exports = {
  selectVariant: selectVariant,
  validateParams: validateParams,
  pluralRulesFor: pluralRulesFor
};
