/**
 * anchor-overlay.js - screen-level overlays bound to ordinary components
 *
 * `screen.anchorOverlay(overlay, anchor, options)` binds a direct child Box
 * of the Screen to an ordinary component living in the normal component tree
 * (possibly inside nested Layouts or scrolling Boxes). On every screen render
 * the normal tree is laid out and painted first; the anchor's actually drawn
 * visible rectangle (already clipped by scrolling ancestors) is then used to
 * place the overlay, which is painted afterwards in binding order so that
 * later bindings cover earlier ones and mouse hit order matches the picture.
 *
 * No third-party dependencies; plain Node standard library only.
 */

'use strict';

/**
 * Minimal structural check for a Blessed node/element.
 */
function isComponent(el) {
  return !!el
    && (typeof el === 'object' || typeof el === 'function')
    && typeof el.render === 'function'
    && typeof el.emit === 'function'
    && Array.isArray(el.children)
    && el.type != null;
}

/**
 * Walk `el`'s parent chain and report whether it reaches `screen`.
 */
function belongsToScreen(el, screen) {
  var cur = el;
  while (cur) {
    if (cur === screen) return true;
    cur = cur.parent;
  }
  return false;
}

/**
 * True when `el` is `ancestor` itself or a descendant of it.
 */
function isSelfOrDescendant(el, ancestor) {
  if (el === ancestor) return true;
  var cur = el && el.parent;
  while (cur) {
    if (cur === ancestor) return true;
    cur = cur.parent;
  }
  return false;
}

/**
 * Validate and normalize the options bag. Throws TypeError for anything
 * outside the contract.
 */
function normalizeOptions(options) {
  var opts = { side: 'bottom', gap: 0 };

  if (options == null) return opts;
  if (typeof options !== 'object') {
    throw new TypeError('anchorOverlay: options must be an object with side and gap');
  }

  if (options.side == null) {
    opts.side = 'bottom';
  } else if (options.side !== 'bottom' && options.side !== 'top') {
    throw new TypeError("anchorOverlay: options.side must be 'bottom' or 'top'");
  } else {
    opts.side = options.side;
  }

  if (options.gap == null) {
    opts.gap = 0;
  } else if (typeof options.gap !== 'number'
      || !Number.isInteger(options.gap)
      || options.gap < 0) {
    throw new TypeError('anchorOverlay: options.gap must be a non-negative integer');
  } else {
    opts.gap = options.gap;
  }

  return opts;
}

/**
 * Snapshot the manual positioning an overlay had before binding. Only the
 * four edge positions are managed by the binding; width/height are untouched.
 */
function snapshotPosition(overlay) {
  var p = overlay.position || {};
  return {
    left: p.left,
    right: p.right,
    top: p.top,
    bottom: p.bottom
  };
}

function restorePosition(overlay, saved) {
  var p = overlay.position;
  if (!p || !saved) return;
  p.left = saved.left;
  p.right = saved.right;
  p.top = saved.top;
  p.bottom = saved.bottom;
}

/**
 * Clear the last painted rectangles of an overlay and every descendant.
 * Coordinates in `lpos` are screen-absolute half-open cells.
 */
function clearSubtreeRegions(screen, root) {
  if (!root) return;
  var els = [root];
  if (typeof root.collectDescendants === 'function') {
    els = els.concat(root.collectDescendants());
  }
  for (var i = 0; i < els.length; i++) {
    var el = els[i];
    var pos = el.lpos;
    if (pos && typeof screen.clearRegion === 'function') {
      screen.clearRegion(pos.xi, pos.xl, pos.yi, pos.yl);
    }
  }
}

/**
 * Drop cached layout rectangles for an overlay subtree so the generic mouse
 * hit loop (which skips elements without `lpos`) cannot reach suppressed
 * overlays or their children.
 */
function dropSubtreeLpos(root) {
  if (!root) return;
  delete root.lpos;
  var descendants = typeof root.collectDescendants === 'function'
    ? root.collectDescendants()
    : [];
  for (var i = 0; i < descendants.length; i++) {
    delete descendants[i].lpos;
  }
}

/**
 * Measure the overlay's outer frame in terminal cells. Explicit integer
 * position sizes are authoritative; otherwise fall back to the last laid
 * out rectangle or the Element size getters.
 */
function overlayOuterSize(overlay) {
  var p = overlay.position || {};
  if (typeof p.width === 'number' && Number.isFinite(p.width)
      && typeof p.height === 'number' && Number.isFinite(p.height)) {
    return { w: p.width, h: p.height };
  }
  var pos = overlay.lpos;
  if (pos) {
    return { w: pos.xl - pos.xi, h: pos.yl - pos.yi };
  }
  var w = typeof overlay.width === 'number' ? overlay.width : (p.width | 0);
  var h = typeof overlay.height === 'number' ? overlay.height : (p.height | 0);
  return { w: w > 0 ? w : 0, h: h > 0 ? h : 0 };
}

/**
 * Clamp one axis so the top/left corner stays inside the screen. When the
 * overlay is larger than the screen the clamped value is 0, i.e. cropping
 * starts at cell 0 on that axis.
 */
function clampCorner(value, size, screenSize) {
  var max = screenSize - size;
  if (max < 0) max = 0;
  if (value < 0) return 0;
  if (value > max) return max;
  return value;
}

/**
 * Resolve the placement of an overlay for one frame.
 *
 * The overlay's outer left edge always aligns with the anchor visible
 * rectangle's left edge. The preferred vertical side is used when it can
 * fully contain the overlay; if it cannot but the opposite side can, the
 * overlay flips. If neither side fits, the preferred side is kept and the
 * top-left corner is clamped into the screen (oversized overlays crop from
 * 0 on the overflowing axis).
 */
function computePlacement(anchorRect, size, screenCols, screenRows, side, gap) {
  var alignX = anchorRect.xi;

  var bottomY = anchorRect.yl + gap;
  var topY = anchorRect.yi - size.h - gap;

  var bottomFits = bottomY >= 0 && bottomY + size.h <= screenRows;
  var topFits = topY >= 0 && topY + size.h <= screenRows;

  var x = alignX;
  var y;
  var clampBoth = false;

  if (side === 'top') {
    if (!topFits && bottomFits) {
      // Preferred top cannot fit; the bottom can fully contain the menu.
      y = bottomY;
    } else {
      y = topY;
      if (!topFits && !bottomFits) clampBoth = true;
    }
  } else {
    if (!bottomFits && topFits) {
      // Preferred bottom cannot fit; the top can fully contain the menu.
      y = topY;
    } else {
      y = bottomY;
      if (!bottomFits && !topFits) clampBoth = true;
    }
  }

  if (clampBoth) {
    x = clampCorner(alignX, size.w, screenCols);
    y = clampCorner(y, size.h, screenRows);
  }

  return { x: x, y: y, flipped: y !== (side === 'top' ? topY : bottomY) };
}

/**
 * Resolve the anchor's actually drawn visible rectangle for this frame.
 * Returns null when the anchor is not part of the screen tree, is hidden
 * (itself or an ancestor), detached, or has no positive laid-out rectangle
 * (e.g. fully scrolled out of a scrolling ancestor). The `lpos` produced by
 * the normal render pass already excludes parts clipped by scrollable
 * ancestors.
 */
function resolveAnchorRect(screen, anchor) {
  if (!isComponent(anchor)) return null;

  if (anchor === screen) {
    return { xi: 0, yi: 0, xl: screen.cols, yl: screen.rows };
  }

  if (anchor.screen !== screen) return null;

  var cur = anchor;
  while (cur && cur !== screen) {
    if (cur.hidden || cur.detached) return null;
    cur = cur.parent;
  }
  if (cur !== screen) return null;

  var pos = anchor.lpos;
  if (!pos) return null;

  var w = pos.xl - pos.xi;
  var h = pos.yl - pos.yi;
  if (!(w > 0) || !(h > 0)) return null;

  return { xi: pos.xi, yi: pos.yi, xl: pos.xl, yl: pos.yl };
}

/**
 * screen.anchorOverlay(overlay, anchor, options)
 *
 * Binds `overlay` (a direct child component of this Screen) to `anchor` (a
 * component in the ordinary tree of the same Screen). Returns an idempotent
 * unbind function. Invalid arguments throw TypeError without touching any
 * existing binding. Rebinding the same overlay replaces its previous binding;
 * the old unbind function becomes a no-op for the new binding.
 */
function anchorOverlay(overlay, anchor, options) {
  var screen = this;

  if (!isComponent(screen) || screen.type !== 'screen') {
    throw new TypeError('anchorOverlay: must be called on a blessed Screen');
  }

  // --- Validate everything before mutating any binding state. ---
  if (!isComponent(overlay) || overlay.type === 'screen') {
    throw new TypeError('anchorOverlay: overlay must be a Screen component (Box)');
  }
  if (overlay.screen !== screen || overlay.parent !== screen) {
    throw new TypeError('anchorOverlay: overlay must be a direct child of this Screen');
  }

  if (!isComponent(anchor)) {
    throw new TypeError('anchorOverlay: anchor must be a component in the Screen tree');
  }
  if (anchor !== screen && (anchor.screen !== screen || !belongsToScreen(anchor, screen))) {
    throw new TypeError('anchorOverlay: anchor must be attached to this same Screen');
  }

  var opts = normalizeOptions(options);

  var list = screen._anchorBindings;
  if (!Array.isArray(list)) {
    list = screen._anchorBindings = [];
  }

  // The anchor must live in the ordinary tree: it must not be any currently
  // bound overlay itself or a descendant of one.
  for (var i = 0; i < list.length; i++) {
    var rec = list[i];
    if (isSelfOrDescendant(anchor, rec.overlay)) {
      throw new TypeError('anchorOverlay: anchor must not be a bound overlay or its descendant');
    }
  }

  // Binding `overlay` makes it a floating layer, so an anchor inside the very
  // overlay being bound would cease to be an ordinary-tree anchor.
  if (isSelfOrDescendant(anchor, overlay)) {
    throw new TypeError('anchorOverlay: anchor must not be the overlay or its descendant');
  }

  // Symmetric graph rule: binding this overlay must not turn an anchor that
  // an EXISTING binding already uses into a descendant of a floating overlay
  // (for example binding a container that already hosts another anchor).
  for (i = 0; i < list.length; i++) {
    if (isSelfOrDescendant(list[i].anchor, overlay)) {
      throw new TypeError('anchorOverlay: binding this overlay would place an existing anchor inside a bound overlay');
    }
  }

  // --- All valid: replace an existing binding for this overlay. ---
  var existingIndex = -1;
  for (i = 0; i < list.length; i++) {
    if (list[i].overlay === overlay) {
      existingIndex = i;
      break;
    }
  }

  var saved;
  if (existingIndex !== -1) {
    var previous = list[existingIndex];
    // Keep the manual position captured before the first binding; the
    // position object has since been driven by the old binding.
    saved = previous.saved;
    list.splice(existingIndex, 1);
    previous.alive = false;
  } else {
    saved = snapshotPosition(overlay);
  }

  var record = {
    overlay: overlay,
    anchor: anchor,
    side: opts.side,
    gap: opts.gap,
    saved: saved,
    alive: true,
    unbound: false
  };
  list.push(record);

  var unbind = function() {
    if (record.unbound) return;
    var idx = list.indexOf(record);
    if (idx === -1) {
      // This record was superseded by a rebind (or already removed): the
      // returned function must not touch the newer binding.
      record.unbound = true;
      return;
    }
    record.unbound = true;
    record.alive = false;
    list.splice(idx, 1);
    restorePosition(overlay, saved);
    // Erase the last anchored paint immediately so no old menu characters
    // or child pixels survive until the next render.
    clearSubtreeRegions(screen, overlay);
  };

  return unbind;
}

/**
 * Begin a render frame: remove the previous frame's overlay pixels from the
 * cell buffer before the ordinary tree is painted. The ordinary pass then
 * repaints any normal content underneath the old overlay rectangles.
 * Returns the set of overlays that must be skipped by the normal child pass.
 */
function beginFrame(screen) {
  var list = Array.isArray(screen._anchorBindings) ? screen._anchorBindings : [];
  var overlaySet = new Set();

  for (var i = 0; i < list.length; i++) {
    var rec = list[i];
    if (!rec || !rec.overlay) continue;
    overlaySet.add(rec.overlay);
    // Clear the previous frame's painted rectangles (overlay plus children).
    // Safe before the normal pass: every visible ordinary component repaints
    // its own rectangle during that pass.
    clearSubtreeRegions(screen, rec.overlay);
  }

  return {
    overlays: overlaySet,
    isOverlay: function(el) { return overlaySet.has(el); }
  };
}

/**
 * After the ordinary tree has been laid out and painted, position every
 * active overlay from the anchor's fresh visible rectangle and paint the
 * overlays in binding order. Later records paint later and therefore cover
 * earlier ones; their depth-first `index` values also put them first in the
 * mouse hit sort (hsort is descending by index).
 */
function renderOverlays(screen) {
  var list = Array.isArray(screen._anchorBindings) ? screen._anchorBindings : [];
  if (!list.length) return;

  for (var i = 0; i < list.length; i++) {
    var rec = list[i];
    var overlay = rec.overlay;
    if (!overlay) continue;

    // If the overlay itself was detached from the Screen there is nothing
    // for this frame to paint; its own detach/remove path cleaned its rect.
    if (overlay.screen !== screen || overlay.parent !== screen) {
      continue;
    }

    // The overlay's own hidden state is owned by the application: never
    // position, render or force-show a hidden menu. hide() already erased
    // its region and the mouse loop excludes the hidden subtree via
    // `visible`.
    if (overlay.hidden) {
      continue;
    }

    var anchorRect = resolveAnchorRect(screen, rec.anchor);
    if (!anchorRect) {
      // Anchor hidden / fully clipped / detached: the menu and its children
      // must have neither pixels (cleared in beginFrame) nor hit targets.
      dropSubtreeLpos(overlay);
      continue;
    }

    var size = overlayOuterSize(overlay);
    var placement = computePlacement(
      anchorRect, size, screen.cols, screen.rows, rec.side, rec.gap);

    // Drive the manual position fields directly; the frame already cleared
    // the old region and the overlay render below lays out from these.
    overlay.position.left = placement.x;
    overlay.position.top = placement.y;

    overlay.index = screen._ci++;
    overlay.render();
  }
}

module.exports = {
  anchorOverlay: anchorOverlay,
  beginFrame: beginFrame,
  renderOverlays: renderOverlays,
  // Exported for unit-level verification of the geometry rules.
  computePlacement: computePlacement,
  normalizeOptions: normalizeOptions
};
