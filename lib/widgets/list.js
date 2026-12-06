/**
 * list.js - list element for blessed
 * Copyright (c) 2013-2015, Christopher Jeffrey and contributors (MIT License).
 * https://github.com/chjj/blessed
 */

/**
 * Modules
 */

var helpers = require('../helpers');

var Node = require('./node');
var Box = require('./box');
var Element = require('./element');

/**
 * List
 */

function List(options) {
  var self = this;

  if (!(this instanceof Node)) {
    return new List(options);
  }

  options = options || {};

  options.ignoreKeys = true;
  // Possibly put this here: this.items = [];
  options.scrollable = true;
  Box.call(this, options);

  this.value = '';
  this.items = [];
  this.ritems = [];
  this.selected = 0;
  this._isList = true;

  // When true, each item may occupy several screen rows: its content is
  // wrapped with the normal Element wrapping rules and the item's box grows
  // to the number of wrapped lines. Scrolling positions are measured in
  // screen rows rather than item indices. When false (the default), every
  // item stays a single row and the historical behavior is untouched.
  this.multiline = options.multiline === true;
  this._itemTops = [];
  this._itemHeights = [];
  this._contentRows = 0;

  if (this.multiline) {
    // The scrollable mixin copied ScrollableBox.prototype._scrollBottom as
    // an own property (the item-count fast path). Replace it with the
    // row-aware accounting below.
    this._scrollBottom = List.prototype._scrollBottom;
  }

  if (!this.style.selected) {
    this.style.selected = {};
    this.style.selected.bg = options.selectedBg;
    this.style.selected.fg = options.selectedFg;
    this.style.selected.bold = options.selectedBold;
    this.style.selected.underline = options.selectedUnderline;
    this.style.selected.blink = options.selectedBlink;
    this.style.selected.inverse = options.selectedInverse;
    this.style.selected.invisible = options.selectedInvisible;
  }

  if (!this.style.item) {
    this.style.item = {};
    this.style.item.bg = options.itemBg;
    this.style.item.fg = options.itemFg;
    this.style.item.bold = options.itemBold;
    this.style.item.underline = options.itemUnderline;
    this.style.item.blink = options.itemBlink;
    this.style.item.inverse = options.itemInverse;
    this.style.item.invisible = options.itemInvisible;
  }

  // Legacy: for apps written before the addition of item attributes.
  ['bg', 'fg', 'bold', 'underline',
   'blink', 'inverse', 'invisible'].forEach(function(name) {
    if (self.style[name] != null && self.style.item[name] == null) {
      self.style.item[name] = self.style[name];
    }
  });

  if (this.options.itemHoverBg) {
    this.options.itemHoverEffects = { bg: this.options.itemHoverBg };
  }

  if (this.options.itemHoverEffects) {
    this.style.item.hover = this.options.itemHoverEffects;
  }

  if (this.options.itemFocusEffects) {
    this.style.item.focus = this.options.itemFocusEffects;
  }

  this.interactive = options.interactive !== false;

  this.mouse = options.mouse || false;

  if (options.items) {
    this.ritems = options.items;
    options.items.forEach(this.add.bind(this));
  }

  this.select(0);

  if (options.mouse) {
    this.screen._listenMouse(this);
    this.on('element wheeldown', function() {
      self.select(self.selected + 2);
      self.screen.render();
    });
    this.on('element wheelup', function() {
      self.select(self.selected - 2);
      self.screen.render();
    });
  }

  if (options.keys) {
    this.on('keypress', function(ch, key) {
      if (key.name === 'up' || (options.vi && key.name === 'k')) {
        self.up();
        self.screen.render();
        return;
      }
      if (key.name === 'down' || (options.vi && key.name === 'j')) {
        self.down();
        self.screen.render();
        return;
      }
      if (key.name === 'enter'
          || (options.vi && key.name === 'l' && !key.shift)) {
        self.enterSelected();
        return;
      }
      if (key.name === 'escape' || (options.vi && key.name === 'q')) {
        self.cancelSelected();
        return;
      }
      if (options.vi && key.name === 'u' && key.ctrl) {
        self.move(-((self.height - self.iheight) / 2) | 0);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'd' && key.ctrl) {
        self.move((self.height - self.iheight) / 2 | 0);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'b' && key.ctrl) {
        self.move(-(self.height - self.iheight));
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'f' && key.ctrl) {
        self.move(self.height - self.iheight);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'h' && key.shift) {
        self.move(self.childBase - self.selected);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'm' && key.shift) {
        // TODO: Maybe use Math.min(this.items.length,
        // ... for calculating visible items elsewhere.
        var visible = Math.min(
          self.height - self.iheight,
          self.items.length) / 2 | 0;
        self.move(self.childBase + visible - self.selected);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'l' && key.shift) {
        // XXX This goes one too far on lists with an odd number of items.
        self.down(self.childBase
          + Math.min(self.height - self.iheight, self.items.length)
          - self.selected);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'g' && !key.shift) {
        self.select(0);
        self.screen.render();
        return;
      }
      if (options.vi && key.name === 'g' && key.shift) {
        self.select(self.items.length - 1);
        self.screen.render();
        return;
      }

      if (options.vi && (key.ch === '/' || key.ch === '?')) {
        if (typeof self.options.search !== 'function') {
          return;
        }
        return self.options.search(function(err, value) {
          if (typeof err === 'string' || typeof err === 'function'
              || typeof err === 'number' || (err && err.test)) {
            value = err;
            err = null;
          }
          if (err || !value) return self.screen.render();
          self.select(self.fuzzyFind(value, key.ch === '?'));
          self.screen.render();
        });
      }
    });
  }

  this.on('resize', function() {
    if (self.multiline) {
      // Width (or height) changed: rewrap/remeasure every item against the
      // new content width and keep the selected item visible using the same
      // minimal-scroll rule as selection. The selected item object, index
      // and value are preserved.
      self._layoutMultiline();
      self._scrollMultilineTo(self.selected);
      return;
    }

    var visible = self.height - self.iheight;
    // if (self.selected < visible - 1) {
    if (visible >= self.selected + 1) {
      self.childBase = 0;
      self.childOffset = self.selected;
    } else {
      // Is this supposed to be: self.childBase = visible - self.selected + 1; ?
      self.childBase = self.selected - visible + 1;
      self.childOffset = visible - 1;
    }
  });

  this.on('adopt', function(el) {
    if (!~self.items.indexOf(el)) {
      el.fixed = true;
    }
  });

  // Ensure children are removed from the
  // item list if they are items.
  this.on('remove', function(el) {
    self.removeItem(el);
  });
}

List.prototype.__proto__ = Box.prototype;

List.prototype.type = 'list';

List.prototype.createItem = function(content) {
  var self = this;

  // Note: Could potentially use Button here.
  var options = {
    screen: this.screen,
    content: content,
    align: this.align || 'left',
    top: 0,
    left: 0,
    right: (this.scrollbar ? 1 : 0),
    tags: this.parseTags,
    height: 1,
    hoverEffects: this.mouse ? this.style.item.hover : null,
    focusEffects: this.mouse ? this.style.item.focus : null,
    autoFocus: false
  };

  // Multiline items can be taller than the viewport. Keep their rendered
  // box (and therefore the coordinates the screen's mouse dispatch hits)
  // inside the list's actual content area: border and padding insets are
  // honored by Element's noOverflow clipping.
  if (this.multiline) {
    options.noOverflow = true;
  }

  if (!this.screen.autoPadding) {
    options.top = 1;
    options.left = this.ileft;
    options.right = this.iright + (this.scrollbar ? 1 : 0);
  }

  // if (this.shrink) {
  // XXX NOTE: Maybe just do this on all shrinkage once autoPadding is default?
  if (this.shrink && this.options.normalShrink) {
    delete options.right;
    options.width = 'shrink';
  }

  ['bg', 'fg', 'bold', 'underline',
   'blink', 'inverse', 'invisible'].forEach(function(name) {
    options[name] = function() {
      var attr = self.items[self.selected] === item && self.interactive
        ? self.style.selected[name]
        : self.style.item[name];
      if (typeof attr === 'function') attr = attr(item);
      return attr;
    };
  });

  if (this.style.transparent) {
    options.transparent = true;
  }

  var item = new Box(options);

  if (this.mouse) {
    item.on('click', function() {
      self.focus();
      if (self.items[self.selected] === item) {
        self.emit('action', item, self.selected);
        self.emit('select', item, self.selected);
        return;
      }
      self.select(item);
      self.screen.render();
    });
  }

  this.emit('create item');

  return item;
};

List.prototype.add =
List.prototype.addItem =
List.prototype.appendItem = function(content) {
  content = typeof content === 'string' ? content : content.getContent();

  var item = this.createItem(content);
  if (this.multiline) {
    // The row layout is recomputed by _layoutMultiline(); the initial top
    // is only a placeholder.
    item.position.top = 0;
  } else {
    item.position.top = this.items.length;
    if (!this.screen.autoPadding) {
      item.position.top = this.itop + this.items.length;
    }
  }

  this.ritems.push(content);
  this.items.push(item);
  this.append(item);

  if (this.multiline) {
    this._layoutMultiline();
  }

  if (this.items.length === 1) {
    this.select(0);
  }

  this.emit('add item');

  return item;
};

List.prototype.removeItem = function(child) {
  var i = this.getItemIndex(child);
  if (~i && this.items[i]) {
    child = this.items.splice(i, 1)[0];
    this.ritems.splice(i, 1);
    this.remove(child);
    if (this.multiline) {
      this._layoutMultiline();
    } else {
      for (var j = i; j < this.items.length; j++) {
        this.items[j].position.top--;
      }
    }
    if (i === this.selected) {
      this.select(i - 1);
    } else if (this.multiline) {
      // Re-clamp the row scroll range after the row total shrank.
      this._layoutMultiline();
    }
  }
  this.emit('remove item');
  return child;
};

List.prototype.insertItem = function(child, content) {
  content = typeof content === 'string' ? content : content.getContent();
  var i = this.getItemIndex(child);
  if (!~i) return;
  if (i >= this.items.length) return this.appendItem(content);
  var item = this.createItem(content);
  if (this.multiline) {
    item.position.top = 0;
  } else {
    for (var j = i; j < this.items.length; j++) {
      this.items[j].position.top++;
    }
    item.position.top = i + (!this.screen.autoPadding ? 1 : 0);
  }
  this.ritems.splice(i, 0, content);
  this.items.splice(i, 0, item);
  this.append(item);
  if (this.multiline) {
    this._layoutMultiline();
  }
  if (i === this.selected) {
    this.select(i + 1);
  } else if (this.multiline) {
    this._layoutMultiline();
  }
  this.emit('insert item');
};

List.prototype.getItem = function(child) {
  return this.items[this.getItemIndex(child)];
};

List.prototype.setItem = function(child, content) {
  content = typeof content === 'string' ? content : content.getContent();
  var i = this.getItemIndex(child);
  if (!~i) return;
  this.items[i].setContent(content);
  this.ritems[i] = content;
  if (this.multiline) {
    // The new content may wrap to a different number of rows; remeasure the
    // item and every following item so nothing overlaps or keeps stale
    // continuation rows.
    this._layoutMultiline();
  }
};

List.prototype.clearItems = function() {
  return this.setItems([]);
};

List.prototype.setItems = function(items) {
  var original = this.items.slice()
    , selected = this.selected
    , sel = this.ritems[this.selected]
    , i = 0;

  items = items.slice();

  this.select(0);

  for (; i < items.length; i++) {
    if (this.items[i]) {
      this.items[i].setContent(items[i]);
    } else {
      this.add(items[i]);
    }
  }

  for (; i < original.length; i++) {
    this.remove(original[i]);
  }

  this.ritems = items;

  // Try to find our old item if it still exists.
  sel = items.indexOf(sel);
  if (~sel) {
    this.select(sel);
  } else if (items.length === original.length) {
    this.select(selected);
  } else {
    this.select(Math.min(selected, items.length - 1));
  }

  this.emit('set items');
};

List.prototype.pushItem = function(content) {
  this.appendItem(content);
  return this.items.length;
};

List.prototype.popItem = function() {
  return this.removeItem(this.items.length - 1);
};

List.prototype.unshiftItem = function(content) {
  this.insertItem(0, content);
  return this.items.length;
};

List.prototype.shiftItem = function() {
  return this.removeItem(0);
};

List.prototype.spliceItem = function(child, n) {
  var self = this;
  var i = this.getItemIndex(child);
  if (!~i) return;
  var items = Array.prototype.slice.call(arguments, 2);
  var removed = [];
  while (n--) {
    removed.push(this.removeItem(i));
  }
  items.forEach(function(item) {
    self.insertItem(i++, item);
  });
  return removed;
};

List.prototype.find =
List.prototype.fuzzyFind = function(search, back) {
  var start = this.selected + (back ? -1 : 1)
    , i;

  if (typeof search === 'number') search += '';

  if (search && search[0] === '/' && search[search.length - 1] === '/') {
    try {
      search = new RegExp(search.slice(1, -1));
    } catch (e) {
      ;
    }
  }

  var test = typeof search === 'string'
    ? function(item) { return !!~item.indexOf(search); }
    : (search.test ? search.test.bind(search) : search);

  if (typeof test !== 'function') {
    if (this.screen.options.debug) {
      throw new Error('fuzzyFind(): `test` is not a function.');
    }
    return this.selected;
  }

  if (!back) {
    for (i = start; i < this.ritems.length; i++) {
      if (test(helpers.cleanTags(this.ritems[i]))) return i;
    }
    for (i = 0; i < start; i++) {
      if (test(helpers.cleanTags(this.ritems[i]))) return i;
    }
  } else {
    for (i = start; i >= 0; i--) {
      if (test(helpers.cleanTags(this.ritems[i]))) return i;
    }
    for (i = this.ritems.length - 1; i > start; i--) {
      if (test(helpers.cleanTags(this.ritems[i]))) return i;
    }
  }

  return this.selected;
};

List.prototype.getItemIndex = function(child) {
  if (typeof child === 'number') {
    return child;
  } else if (typeof child === 'string') {
    var i = this.ritems.indexOf(child);
    if (~i) return i;
    for (i = 0; i < this.ritems.length; i++) {
      if (helpers.cleanTags(this.ritems[i]) === child) {
        return i;
      }
    }
    return -1;
  } else {
    return this.items.indexOf(child);
  }
};

List.prototype.select = function(index) {
  if (!this.interactive) {
    return;
  }

  if (!this.items.length) {
    this.selected = 0;
    this.value = '';
    if (this.multiline) {
      this.childBase = 0;
      this.childOffset = 0;
    } else {
      this.scrollTo(0);
    }
    return;
  }

  if (typeof index === 'object') {
    index = this.items.indexOf(index);
  }

  if (index < 0) {
    index = 0;
  } else if (index >= this.items.length) {
    index = this.items.length - 1;
  }

  if (this.selected === index && this._listInitialized) return;
  this._listInitialized = true;

  this.selected = index;
  this.value = helpers.cleanTags(this.ritems[this.selected]);
  if (!this.parent) return;

  if (this.multiline) {
    this._scrollMultilineTo(this.selected);
  } else {
    this.scrollTo(this.selected);
  }

  // XXX Move `action` and `select` events here.
  this.emit('select item', this.items[this.selected], this.selected);
};

List.prototype.move = function(offset) {
  this.select(this.selected + offset);
};

List.prototype.up = function(offset) {
  this.move(-(offset || 1));
};

List.prototype.down = function(offset) {
  this.move(offset || 1);
};

List.prototype.pick = function(label, callback) {
  if (!callback) {
    callback = label;
    label = null;
  }

  if (!this.interactive) {
    return callback();
  }

  var self = this;
  var focused = this.screen.focused;
  if (focused && focused._done) focused._done('stop');
  this.screen.saveFocus();

  // XXX Keep above:
  // var parent = this.parent;
  // this.detach();
  // parent.append(this);

  this.focus();
  this.show();
  this.select(0);
  if (label) this.setLabel(label);
  this.screen.render();
  this.once('action', function(el, selected) {
    if (label) self.removeLabel();
    self.screen.restoreFocus();
    self.hide();
    self.screen.render();
    if (!el) return callback();
    return callback(null, helpers.cleanTags(self.ritems[selected]));
  });
};

List.prototype.enterSelected = function(i) {
  if (i != null) this.select(i);
  this.emit('action', this.items[this.selected], this.selected);
  this.emit('select', this.items[this.selected], this.selected);
};

List.prototype.cancelSelected = function(i) {
  if (i != null) this.select(i);
  this.emit('action');
  this.emit('cancel');
};

/**
 * Multiline layout
 *
 * Each item is a normal Box whose content is wrapped by Element's existing
 * `_wrapContent` (tags, character widths, explicit newlines and the screen's
 * unicode rules all apply). We only measure the resulting wrapped line count
 * and stack the item boxes at cumulative row offsets. No separate text
 * layout is implemented here.
 */

// Total number of screen rows occupied by all items. Used by the scrollable
// box machinery (scroll range, scrollbar). The scrollable mixin normally
// gives lists an item-count fast path; for multiline lists the unit is rows.
List.prototype._scrollBottom = function() {
  if (this.multiline) {
    return this._contentRows || 0;
  }
  return this.items ? this.items.length : 0;
};

// Re-wrap (if the content width changed) and re-stack every item. Runs on
// item mutations, list/screen resizes and at the start of every render while
// multiline is enabled, so positions are always consistent with the current
// content width and no old continuation rows can linger as layout state.
List.prototype._layoutMultiline = function() {
  if (!this.multiline) return;

  var top = 0
    , i
    , item
    , h;

  this._itemTops = new Array(this.items.length);
  this._itemHeights = new Array(this.items.length);

  for (i = 0; i < this.items.length; i++) {
    item = this.items[i];

    // parseContent is cached unless the width or content changed; calling it
    // here makes the measurement correct even when the list resize event
    // fires before the items' own resize listeners.
    item.parseContent();

    h = item._clines && item._clines.length ? item._clines.length : 1;
    if (!isFinite(h) || h < 1) h = 1;

    this._itemHeights[i] = h;
    this._itemTops[i] = top;

    // Write the position fields directly: the height/top setters would emit
    // resize events and clearPos() while a render is in progress.
    item.position.height = h;
    item.position.top = top;

    top += h;
  }

  this._contentRows = top;

  // Never leave the scroll base outside the legal row range.
  var visible = this.height - this.iheight;
  if (!(visible > 0)) visible = 1;
  var maxBase = Math.max(0, this._contentRows - visible);
  if (this.childBase > maxBase) {
    this.childBase = maxBase;
  }
  if (this.childBase < 0) {
    this.childBase = 0;
  }
};

// Scroll (in content rows) so item `i` is fully visible with the smallest
// possible movement from the current base. An item taller than the viewport
// is aligned so its first row is at the top (no back-and-forth jumping).
List.prototype._scrollMultilineTo = function(i) {
  this._layoutMultiline();

  var n = this.items.length;
  if (!n) {
    this.childBase = 0;
    this.childOffset = 0;
    return;
  }

  if (i == null) i = this.selected;
  if (typeof i === 'object') i = this.items.indexOf(i);
  if (i < 0) i = 0;
  if (i >= n) i = n - 1;

  var visible = this.height - this.iheight;
  if (!(visible > 0)) visible = 1;

  var rows = this._contentRows;
  var maxBase = Math.max(0, rows - visible);
  var top = this._itemTops[i];
  var h = this._itemHeights[i];
  var base = Math.max(0, Math.min(maxBase, this.childBase || 0));
  var target;

  if (h > visible) {
    // Taller than the viewport: show the item's first line.
    target = top;
  } else {
    // Legal bases that keep the whole item inside the viewport:
    //   base <= top            (first row visible)
    //   base + visible >= top + h  (last row visible)
    var lo = Math.max(0, top + h - visible);
    var hi = Math.min(maxBase, top);

    if (base < lo) {
      target = lo; // scroll down just enough
    } else if (base > hi) {
      target = hi; // scroll up just enough
    } else {
      target = base; // already fully visible
    }
  }

  target = Math.max(0, Math.min(maxBase, target));

  this.childBase = target;
  // childOffset is not used for rendering (childBase is), but the scrollbar
  // indicator and getScrollPerc() combine the two; keep it at the selected
  // item's first-row offset within the viewport.
  this.childOffset = Math.max(0, Math.min(visible - 1, top - target));

  this.emit('scroll');
};

// Ensure multiline geometry is fresh before the normal Element render draws
// the list and its item children.
List.prototype.render = function() {
  if (this.multiline) {
    this._layoutMultiline();
  }
  return Element.prototype.render.call(this);
};

/**
 * Expose
 */

module.exports = List;
