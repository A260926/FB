/**
 * width-policy.js - per-screen column width overrides
 *
 * A width policy only replaces the column width of the code points it lists.
 * Every other character keeps the upstream blessed.unicode rules, and
 * combining marks stay zero-width. The independent blessed.unicode helpers
 * always measure against the default table and are unaffected by policies.
 */

var unicode = require('./unicode');

/**
 * Validate and normalize a width-override table.
 *
 * Keys must be exactly one Unicode scalar value whose upstream width is
 * non-zero and printable: control characters, lone surrogates, combining
 * marks and multi-character keys are rejected. Values must be the numbers
 * 1 or 2. The whole table is inspected before anything is returned, so a
 * failing call leaves the caller's state untouched.
 */
function normalizeTable(table) {
  if (table == null
      || typeof table !== 'object'
      || Array.isArray(table)) {
    throw new TypeError('Width overrides must be a plain object.');
  }

  var proto = Object.getPrototypeOf(table);
  if (proto !== Object.prototype && proto !== null) {
    throw new TypeError('Width overrides must be a plain object.');
  }

  var keys = Object.keys(table);
  var out = Object.create(null);

  for (var k = 0; k < keys.length; k++) {
    var key = keys[k];
    var value = table[key];

    // Exactly one Unicode scalar: one code point, no lone surrogates,
    // no combining marks, no control characters, no multi-char strings.
    var point = unicode.codePointAt(key, 0);
    if (typeof point !== 'number' || key.length === 0) {
      throw new TypeError('Width override keys must be exactly one Unicode'
        + ' scalar value: ' + JSON.stringify(key));
    }

    // Lone surrogate halves are not Unicode scalar values.
    if (point >= 0xd800 && point <= 0xdfff) {
      throw new TypeError('Width override keys may not be lone surrogate'
        + ' code units: ' + JSON.stringify(key));
    }

    // The whole key must consist of that one scalar, astral pairs included.
    var scalarLength = point > 0xffff ? 2 : 1;
    if (key.length !== scalarLength) {
      throw new TypeError('Width override keys must be exactly one Unicode'
        + ' scalar value: ' + JSON.stringify(key));
    }

    // C0/C1 control characters (NUL, tab, DEL, ...) are not printable.
    if (point < 0x20 || (point >= 0x7f && point < 0xa0)) {
      throw new TypeError('Width override keys may not be control'
        + ' characters: ' + JSON.stringify(key));
    }

    if (unicode.combining[point]) {
      throw new TypeError('Width override keys may not be combining'
        + ' characters: ' + JSON.stringify(key));
    }

    if (unicode.defaultCharWidth(point) === 0) {
      throw new TypeError('Width override keys must be printable characters'
        + ' with a non-zero default width: ' + JSON.stringify(key));
    }

    if (value !== 1 && value !== 2) {
      throw new TypeError('Width override values must be 1 or 2: '
        + JSON.stringify(key) + ' -> ' + String(value));
    }

    out[point] = value;
  }

  return out;
}

function WidthPolicy() {
  // Code point -> width (1 or 2). An empty map means the default table.
  this.map = Object.create(null);
  this.generation = 0;
}

WidthPolicy.prototype.copy = function() {
  var out = {};
  var map = this.map;
  Object.keys(map).forEach(function(point) {
    out[unicode.fromCodePoint(+point)] = map[point];
  });
  return out;
};

WidthPolicy.prototype.charWidth = function(str, i) {
  var point = typeof str !== 'number'
    ? unicode.codePointAt(str, i || 0)
    : str;

  if (point == null) return 0;

  var width = this.map[point];
  if (width === 1 || width === 2) return width;

  return unicode.defaultCharWidth(point);
};

WidthPolicy.prototype.strWidth = function(str) {
  var width = 0;
  for (var i = 0; i < str.length; i++) {
    width += this.charWidth(str, i);
    if (unicode.isSurrogate(str, i)) i++;
  }
  return width;
};

// Width of the first complete code point of `text`.
WidthPolicy.prototype.firstCharWidth = function(text) {
  if (!text) return 0;
  return this.charWidth(text, 0);
};

// Whether the first complete code point of `text` occupies two columns.
WidthPolicy.prototype.isWide = function(text) {
  return this.firstCharWidth(text) === 2;
};

WidthPolicy.normalizeTable = normalizeTable;

module.exports = WidthPolicy;
