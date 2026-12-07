'use strict';

/**
 * test/anchored-overlay.cjs
 *
 * Checks for Screen#anchorOverlay. The runner (task_support/check-worker.cjs)
 * loads `cases` and invokes each group with a check callback offering
 * check(value, label), check.equal(a, b, label) and check.deepEqual(a, b, label).
 *
 * The groups exercise real Blessed Screens over the in-memory terminal stream
 * from task_support/screen.cjs: actual cell buffers (screen.lines), lpos
 * rectangles, render/draw counts and Program mouse events.
 */

const assert = require('node:assert/strict');
const blessed = require('../');
const { createScreen, cells, mouse } = require('../task_support/screen.cjs');
const fixture = require('../fixtures/support-desk.json');

function rowText(s, y) {
  return cells(s)[y] || '';
}

function allText(s) {
  return cells(s).join('\n');
}

function click(s, x, y, action) {
  mouse(s, x, y, action || 'mousedown');
}

/**
 * The normal support-desk tree from fixtures/support-desk.json: the ACTIONS
 * menu is created as a Screen direct child FIRST, then the nested Layout and
 * its ticket boxes. `anchor` is the middle ticket (beta).
 */
function buildDesk(screen) {
  const menu = blessed.box({
    parent: screen,
    left: 0,
    top: 0,
    width: fixture.overlay.width,
    height: fixture.overlay.height,
    content: fixture.overlay.content,
    mouse: true
  });
  const panel = blessed.layout({
    parent: screen,
    left: 1,
    top: 1,
    width: 25,
    height: 8,
    layout: 'inline'
  });
  const items = fixture.items.map(function (item) {
    return blessed.box({
      parent: panel,
      width: item.width,
      height: item.height,
      content: item.label,
      mouse: true
    });
  });
  return { menu: menu, panel: panel, items: items, anchor: items[1] };
}

/**
 * Wrap an element's render to count how many times the ordinary component
 * is actually painted by screen.render().
 */
function countRenders(el) {
  let n = 0;
  const original = el.render;
  el.render = function () {
    n++;
    return original.apply(this, arguments);
  };
  return function () { return n; };
}

function countDraws(screen) {
  let n = 0;
  const original = screen.draw;
  screen.draw = function () {
    n++;
    return original.apply(this, arguments);
  };
  return function () { return n; };
}

const cases = {};

/* ------------------------------------------------------------------ */
/* frame: geometry, ordering independence, paint counts, lifecycle     */
/* ------------------------------------------------------------------ */

cases.frame = async function frame(check) {
  // --- Main fixture scenario: menu first, anchor laid out inside Layout. ---
  const io = createScreen(fixture.width, fixture.height);
  try {
    const s = io.screen;
    const desk = buildDesk(s);
    const menu = desk.menu;
    const panel = desk.panel;
    const anchor = desk.anchor;

    const anchorCount = countRenders(anchor);
    const drawCount = countDraws(s);

    let menuHits = 0;
    menu.on('mousedown', function () { menuHits++; });

    // Unbound first render: the menu keeps its manual (0,0) position.
    s.render();
    check.equal(anchorCount(), 1, 'frame: anchor renders exactly once on the first render');
    check.equal(drawCount(), 1, 'frame: exactly one screen draw on first render');
    check.equal(menu.lpos.xi, 0, 'frame: unbound menu manual left is 0');
    check.equal(menu.lpos.yi, 0, 'frame: unbound menu manual top is 0');
    check.equal(rowText(s, 0).slice(0, 7), 'ACTIONS', 'frame: manual menu is painted at (0,0)');

    // Bind after the anchor already has a fresh laid-out rectangle.
    const unbindOld = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });
    s.render();
    check.equal(anchorCount(), 2, 'frame: anchored render paints anchor exactly once more (no extra normal render)');
    check.equal(drawCount(), 2, 'frame: anchored render performs exactly one draw');
    check.equal(menu.lpos.xi, 13, 'frame: menu left aligns with beta visible left (13)');
    check.equal(menu.lpos.yi, 3, 'frame: bottom placement uses anchor bottom edge (y=3)');
    check.equal(rowText(s, 3).slice(13, 20), 'ACTIONS', 'frame: anchored menu cells contain ACTIONS at row 3');
    check.equal(rowText(s, 0).trim(), '', 'frame: old manual menu region at (0,0) is cleared');
    check.equal(anchor.lpos.xi, 13, 'frame: anchor rect comes from the actual layout');
    check.equal(anchor.lpos.yi, 1, 'frame: anchor rect top is 1');

    click(s, 14, 3);
    check.equal(menuHits, 1, 'frame: Program mousedown at menu cell reaches the menu');

    // Layout rewrap: narrow the panel, beta moves to (1,3)-(13,5).
    panel.width = 14;
    s.render();
    check.equal(anchorCount(), 3, 'frame: rewrap render still paints the anchor once');
    check.equal(menu.lpos.xi, 1, 'frame: menu follows rewrapped anchor left (1)');
    check.equal(menu.lpos.yi, 5, 'frame: menu follows rewrapped anchor bottom (y=5)');
    check.equal(rowText(s, 3).slice(13, 21).replace(/ /g, ''), '',
      'frame: old menu columns 13-20 on row 3 are fully cleared');
    check.equal(rowText(s, 4).slice(13, 21).replace(/ /g, ''), '',
      'frame: old menu columns 13-20 on row 4 are fully cleared');
    check(!/ACTION|CTIO|TION/.test(rowText(s, 3)) && !/ACTION|CTIO|TION/.test(rowText(s, 4)),
      'frame: no stale ACTIONS fragments remain on the old menu rows 3-4');

    click(s, 2, 5);
    check.equal(menuHits, 2, 'frame: moved menu receives the click above gamma (top of stack)');

    // Rebind the same overlay to alpha with preferred side top. Alpha is at
    // (1,1)-(13,3) after the wrap: top cannot fit (y=-1), bottom can -> flip.
    const unbindNew = s.anchorOverlay(menu, desk.items[0], { side: 'top', gap: 0 });
    unbindOld(); // the superseded unbind must be a no-op for the new binding
    s.render();
    check.equal(s._anchorBindings.length, 1, 'frame: rebind replaces the old binding (one record)');
    check.equal(s._anchorBindings[0].anchor, desk.items[0], 'frame: active binding targets alpha');
    check.equal(menu.lpos.xi, 1, 'frame: flipped menu left aligns alpha left (1)');
    check.equal(menu.lpos.yi, 3, 'frame: top preference flips to bottom (y=3)');
    click(s, 2, 3);
    check.equal(menuHits, 3, 'frame: flipped menu receives the click at (2,3) over beta');

    unbindOld(); // idempotent stale unbind
    s.render();
    check.equal(s._anchorBindings.length, 1, 'frame: old unbind stays a no-op after replacement');
    check.equal(menu.lpos.yi, 3, 'frame: new binding remains active after stale unbind');

    // The current unbind is idempotent and restores the pre-bind manual spot.
    unbindNew();
    unbindNew();
    s.render();
    check.equal(s._anchorBindings.length, 0, 'frame: current unbind removes the binding');
    check.equal(menu.lpos.xi, 0, 'frame: unbind restores manual left 0');
    check.equal(menu.lpos.yi, 0, 'frame: unbind restores manual top 0');
    check.equal(allText(s).split('ACTIONS').length - 1, 1, 'frame: exactly one ACTIONS after unbind');
    check.equal(rowText(s, 3).indexOf('ACTION'), -1, 'frame: flipped region row 3 has no menu remnant');
    check.equal(rowText(s, 5).indexOf('ACTION'), -1, 'frame: old wrapped region row 5 has no menu remnant');
  } finally {
    io.close();
  }

  // --- Geometry rules: gap, preferred side, flip, clamp, oversized crop. ---
  const geo = createScreen(30, 12);
  try {
    const s = geo.screen;

    const anchorEdge = blessed.box({ parent: s, left: 5, top: 2, width: 4, height: 2, content: 'A' });
    const gapMenu = blessed.box({ parent: s, width: 6, height: 2, content: 'G' });
    const ubGap = s.anchorOverlay(gapMenu, anchorEdge, { side: 'bottom', gap: 1 });
    s.render();
    check.deepEqual({ x: gapMenu.lpos.xi, y: gapMenu.lpos.yi }, { x: 5, y: 5 },
      'frame: gap=1 places menu one cell below anchor bottom (y=5)');

    const topMenu = blessed.box({ parent: s, width: 6, height: 2, content: 'T' });
    const ubTop = s.anchorOverlay(topMenu, anchorEdge, { side: 'top', gap: 0 });
    s.render();
    check.deepEqual({ x: topMenu.lpos.xi, y: topMenu.lpos.yi }, { x: 5, y: 0 },
      'frame: top side places menu above anchor (y=0)');

    // Neither vertical side fully fits a 10x10 menu near the bottom-right;
    // keep preferred bottom and clamp the top-left into the 30x12 screen.
    const cornerAnchor = blessed.box({ parent: s, left: 28, top: 5, width: 4, height: 1, content: 'C' });
    const clampMenu = blessed.box({ parent: s, width: 10, height: 10, content: 'CLAMP' });
    const ubClamp = s.anchorOverlay(clampMenu, cornerAnchor, { side: 'bottom', gap: 0 });
    s.render();
    check.deepEqual({ x: clampMenu.lpos.xi, y: clampMenu.lpos.yi }, { x: 20, y: 2 },
      'frame: both sides fail -> top-left clamped inside screen (20,2)');

    // Menu larger than the screen: clamp to 0 on both axes and crop from 0.
    const bigAnchor = blessed.box({ parent: s, left: 2, top: 5, width: 4, height: 1, content: 'B' });
    const hugeMenu = blessed.box({ parent: s, width: 40, height: 20, content: 'HUGE' });
    const ubHuge = s.anchorOverlay(hugeMenu, bigAnchor, { side: 'bottom', gap: 0 });
    s.render();
    check.deepEqual({ x: hugeMenu.lpos.xi, y: hugeMenu.lpos.yi }, { x: 0, y: 0 },
      'frame: oversized menu starts at (0,0) for cropping');
    check.equal(rowText(s, 0)[0], 'H', 'frame: oversized menu first cell is painted at screen origin');
    check.equal(cells(s).length, 12, 'frame: cell buffer stays at screen row count');
    check.equal(cells(s)[0].length, 30, 'frame: cell buffer stays at screen column count');

    // Top with gap that still fits.
    const topAnchor = blessed.box({ parent: s, left: 5, top: 6, width: 4, height: 2, content: 'TA' });
    const gapTopMenu = blessed.box({ parent: s, width: 6, height: 2, content: 'GT' });
    const ubGapTop = s.anchorOverlay(gapTopMenu, topAnchor, { side: 'top', gap: 1 });
    s.render();
    check.deepEqual({ x: gapTopMenu.lpos.xi, y: gapTopMenu.lpos.yi }, { x: 5, y: 3 },
      'frame: top+gap placement y = anchorTop - menuH - gap = 3');

    ubGap(); ubTop(); ubClamp(); ubHuge(); ubGapTop();
  } finally {
    geo.close();
  }

  // --- Validation: TypeError, no state change, graph integrity. ---
  const val = createScreen(20, 10);
  const other = createScreen(10, 8);
  try {
    const s = val.screen;
    const menu = blessed.box({ parent: s, width: 5, height: 1, content: 'M' });
    const nested = blessed.layout({ parent: s, left: 0, top: 0, width: 10, height: 5 });
    const deep = blessed.box({ parent: nested, width: 3, height: 1, content: 'D' });
    const otherBox = blessed.box({ parent: other.screen, width: 2, height: 1, content: 'O' });
    const good = blessed.box({ parent: s, width: 3, height: 1, content: 'G' });

    function expectTypeError(fn, label) {
      let err = null;
      try { fn(); } catch (e) { err = e; }
      check(err instanceof TypeError, label + ' (got ' + (err && err.constructor.name) + ')');
    }

    expectTypeError(function () { s.anchorOverlay(null, good); }, 'frame-validate: null overlay');
    expectTypeError(function () { s.anchorOverlay(undefined, good); }, 'frame-validate: undefined overlay');
    expectTypeError(function () { s.anchorOverlay(menu, null); }, 'frame-validate: null anchor');
    expectTypeError(function () { s.anchorOverlay(deep, good); }, 'frame-validate: overlay nested in Layout is not a direct Screen child');
    expectTypeError(function () { s.anchorOverlay(menu, otherBox); }, 'frame-validate: anchor belongs to another Screen');
    expectTypeError(function () { s.anchorOverlay(menu, menu); }, 'frame-validate: anchor is the overlay itself');
    expectTypeError(function () { s.anchorOverlay(menu, good, { side: 'left' }); }, 'frame-validate: bad side');
    expectTypeError(function () { s.anchorOverlay(menu, good, { side: 'BOTTOM' }); }, 'frame-validate: case-sensitive side');
    expectTypeError(function () { s.anchorOverlay(menu, good, { gap: -1 }); }, 'frame-validate: negative gap');
    expectTypeError(function () { s.anchorOverlay(menu, good, { gap: 1.5 }); }, 'frame-validate: fractional gap');
    expectTypeError(function () { s.anchorOverlay(menu, good, { gap: '2' }); }, 'frame-validate: string gap');
    expectTypeError(function () { s.anchorOverlay(menu, good, 'bottom'); }, 'frame-validate: options must be an object');

    // A valid binding survives invalid rebind attempts unchanged.
    const ub = s.anchorOverlay(menu, good, { side: 'top', gap: 1 });
    s.render();
    const before = { x: menu.lpos.xi, y: menu.lpos.yi };
    expectTypeError(function () { s.anchorOverlay(menu, deep, { side: 'nope' }); }, 'frame-validate: invalid rebind side throws');
    expectTypeError(function () { s.anchorOverlay(menu, good, { gap: -3 }); }, 'frame-validate: invalid rebind gap throws');
    s.render();
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, before, 'frame-validate: existing binding position unchanged after failed rebind');
    check.equal(s._anchorBindings.length, 1, 'frame-validate: still exactly one binding after failures');

    // An anchor inside (or equal to) an already bound overlay is rejected.
    const overlay2 = blessed.box({ parent: s, width: 4, height: 1, content: 'O2' });
    const inner = blessed.box({ parent: overlay2, width: 2, height: 1, content: 'I' });
    const ub2 = s.anchorOverlay(overlay2, good, {});
    s.render();
    expectTypeError(function () { s.anchorOverlay(menu, inner); }, 'frame-validate: anchor inside a bound overlay rejected');
    expectTypeError(function () { s.anchorOverlay(menu, overlay2); }, 'frame-validate: anchor equal to a bound overlay rejected');
    check.equal(s._anchorBindings.length, 2, 'frame-validate: rejected bindings add no records');

    ub();
    ub2();
  } finally {
    other.close();
    val.close();
  }

  // --- Symmetric graph rule: binding a container that already hosts another
  // binding's anchor must throw and leave all existing bindings untouched. ---
  const graph = createScreen(20, 10);
  try {
    const gs = graph.screen;
    const host = blessed.box({ parent: gs, left: 0, top: 0, width: 12, height: 6, content: 'HOST' });
    const hostedAnchor = blessed.box({ parent: host, left: 0, top: 0, width: 4, height: 1, content: 'HA' });
    const otherOverlay = blessed.box({ parent: gs, width: 4, height: 1, content: 'OO', mouse: true });
    const disjoint = blessed.box({ parent: gs, left: 15, top: 8, width: 3, height: 1, content: 'D' });
    let otherHits = 0;
    otherOverlay.on('mousedown', function () { otherHits++; });

    const ubOther = gs.anchorOverlay(otherOverlay, hostedAnchor, { side: 'bottom', gap: 0 });
    gs.render();
    check.equal(gs._anchorBindings.length, 1, 'frame-graph: first binding established');
    check.deepEqual({ x: otherOverlay.lpos.xi, y: otherOverlay.lpos.yi }, { x: 0, y: 1 },
      'frame-graph: overlay follows anchor nested inside the unbound host');
    click(gs, 1, 1);
    check.equal(otherHits, 1, 'frame-graph: nested-anchor overlay receives click');

    let graphErr = null;
    try {
      gs.anchorOverlay(host, disjoint, { side: 'top' });
    } catch (e) { graphErr = e; }
    check(graphErr instanceof TypeError, 'frame-graph: binding a host around an existing anchor throws TypeError');
    check.equal(gs._anchorBindings.length, 1, 'frame-graph: rejected binding adds no record');
    check.equal(gs._anchorBindings[0].overlay, otherOverlay, 'frame-graph: original binding unchanged');
    gs.render();
    check.deepEqual({ x: otherOverlay.lpos.xi, y: otherOverlay.lpos.yi }, { x: 0, y: 1 },
      'frame-graph: original binding still positions after rejected call');
    click(gs, 1, 1);
    check.equal(otherHits, 2, 'frame-graph: original overlay still clickable after rejected binding');

    // Release the inner-anchor binding; the host can now be bound legally.
    ubOther();
    gs.render();
    check.equal(gs._anchorBindings.length, 0, 'frame-graph: unbind clears the record');
    const ubHost = gs.anchorOverlay(host, disjoint, { side: 'top', gap: 0 });
    gs.render();
    check.equal(gs._anchorBindings.length, 1, 'frame-graph: host binds to a disjoint anchor after release');
    check.equal(gs._anchorBindings[0].overlay, host, 'frame-graph: new binding targets the host overlay');
    ubHost();
  } finally {
    graph.close();
  }
};

/* ------------------------------------------------------------------ */
/* visibility: hide/show, ancestors, scroll clipping, detach, resize    */
/* ------------------------------------------------------------------ */

cases.visibility = async function visibility(check) {
  // --- Anchor hide/show; menu owns child components and its own hidden. ---
  const io = createScreen(30, 12);
  try {
    const s = io.screen;
    const menu = blessed.box({ parent: s, left: 0, top: 0, width: 12, height: 3, mouse: true });
    const openBtn = blessed.box({ parent: menu, left: 0, top: 0, width: 10, height: 1, content: 'OPEN', mouse: true });
    const closeBtn = blessed.box({ parent: menu, left: 0, top: 1, width: 10, height: 1, content: 'CLOSE', mouse: true });
    let openHits = 0, closeHits = 0, menuHits = 0;
    openBtn.on('mousedown', function () { openHits++; });
    closeBtn.on('mousedown', function () { closeHits++; });
    menu.on('mousedown', function () { menuHits++; });

    const panel = blessed.layout({ parent: s, left: 1, top: 1, width: 25, height: 8 });
    const items = fixture.items.map(function (item) {
      return blessed.box({ parent: panel, width: item.width, height: item.height, content: item.label, mouse: true });
    });
    const anchor = items[1];
    const ub = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });
    s.render();

    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, { x: 13, y: 3 }, 'vis: menu anchored at (13,3)');
    check.deepEqual({ x: openBtn.lpos.xi, y: openBtn.lpos.yi }, { x: 13, y: 3 }, 'vis: menu child OPEN follows menu');
    check.deepEqual({ x: closeBtn.lpos.xi, y: closeBtn.lpos.yi }, { x: 13, y: 4 }, 'vis: menu child CLOSE on second row');
    check.equal(rowText(s, 3).slice(13, 17), 'OPEN', 'vis: OPEN child cells painted');
    check.equal(rowText(s, 4).slice(13, 18), 'CLOSE', 'vis: CLOSE child cells painted');

    click(s, 14, 3);
    check.equal(openHits, 1, 'vis: Program mouse reaches OPEN child');
    click(s, 14, 4);
    check.equal(closeHits, 1, 'vis: Program mouse reaches CLOSE child');
    click(s, 13, 5);
    check.equal(menuHits, 1, 'vis: menu body receives clicks on its own cells');

    anchor.hide();
    s.render();
    check(!allText(s).includes('OPEN') && !allText(s).includes('CLOSE'),
      'vis: hidden anchor removes menu and all child pixels');
    check(!menu.lpos && !openBtn.lpos && !closeBtn.lpos, 'vis: menu subtree lpos dropped (no stale hit rects)');
    click(s, 14, 3);
    click(s, 14, 4);
    click(s, 13, 5);
    check.equal(openHits, 1, 'vis: OPEN no longer hit while anchor hidden');
    check.equal(closeHits, 1, 'vis: CLOSE no longer hit while anchor hidden');
    check.equal(menuHits, 1, 'vis: menu body no longer hit while anchor hidden');

    anchor.show();
    s.render();
    check(menu.lpos && openBtn.lpos && closeBtn.lpos, 'vis: anchor show restores menu subtree layout');
    check.equal(rowText(s, 3).slice(13, 17), 'OPEN', 'vis: OPEN repainted after anchor recovery');
    click(s, 14, 3);
    check.equal(openHits, 2, 'vis: OPEN click works after anchor recovery');

    // The menu's own hidden state is preserved and never auto-cleared.
    menu.hide();
    s.render();
    check.equal(menu.hidden, true, 'vis: menu.hide() records hidden state');
    check(!allText(s).includes('OPEN'), 'vis: user-hidden menu leaves no pixels');
    click(s, 14, 3);
    check.equal(openHits, 2, 'vis: user-hidden menu child gets no mouse event');

    anchor.hide();
    s.render();
    anchor.show();
    s.render();
    check.equal(menu.hidden, true, 'vis: menu stays hidden through anchor hide/show cycles');
    check(!allText(s).includes('OPEN'), 'vis: hidden menu is not automatically shown');

    menu.show();
    s.render();
    check.equal(menu.hidden, false, 'vis: explicit menu.show() restores the menu');
    check.equal(rowText(s, 3).slice(13, 17), 'OPEN', 'vis: menu content returns after explicit show');
    click(s, 14, 3);
    check.equal(openHits, 3, 'vis: OPEN click works after explicit menu show');

    ub();
  } finally {
    io.close();
  }

  // --- A hidden ancestor hides the menu; showing it restores the menu. ---
  const anc = createScreen(30, 12);
  try {
    const s = anc.screen;
    const group = blessed.box({ parent: s, left: 1, top: 1, width: 26, height: 9 });
    const deck = blessed.layout({ parent: group, left: 0, top: 0, width: 24, height: 7 });
    const cards = [0, 1, 2].map(function (i) {
      return blessed.box({ parent: deck, width: 10, height: 2, content: 'T' + i });
    });
    const anchor = cards[1];
    const menu = blessed.box({ parent: s, width: 5, height: 1, content: 'MENU', mouse: true });
    let hits = 0;
    menu.on('mousedown', function () { hits++; });
    const ub = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });
    s.render();

    check.deepEqual({ x: anchor.lpos.xi, y: anchor.lpos.yi }, { x: 11, y: 1 }, 'vis-ancestor: nested anchor rect is absolute (11,1)');
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, { x: 11, y: 3 }, 'vis-ancestor: menu follows nested anchor (11,3)');
    check.equal(rowText(s, 3).slice(11, 15), 'MENU', 'vis-ancestor: menu painted inside nested-layout scenario');

    group.hide();
    s.render();
    check(!allText(s).includes('MENU'), 'vis-ancestor: hidden ancestor removes menu pixels');
    check(!menu.lpos, 'vis-ancestor: menu lpos dropped');
    click(s, 12, 3);
    check.equal(hits, 0, 'vis-ancestor: no menu hit while ancestor hidden');

    group.show();
    s.render();
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, { x: 11, y: 3 }, 'vis-ancestor: menu restored after ancestor show');
    check.equal(rowText(s, 3).slice(11, 15), 'MENU', 'vis-ancestor: menu pixels restored');
    click(s, 12, 3);
    check.equal(hits, 1, 'vis-ancestor: menu click restored');

    ub();
  } finally {
    anc.close();
  }

  // --- Scrolling ancestor: full -> partial -> fully clipped -> recovery. ---
  const scroll = createScreen(24, 10);
  try {
    const s = scroll.screen;
    const scroller = blessed.box({ parent: s, left: 0, top: 0, width: 20, height: 5, scrollable: true });
    const cards = [];
    for (let i = 0; i < 8; i++) {
      cards.push(blessed.box({ parent: scroller, left: 0, top: i * 3, width: 10, height: 2, content: 'CARD' + i }));
    }
    const anchor = cards[3]; // content top 9
    const menu = blessed.box({ parent: s, width: 6, height: 1, content: 'MENU', mouse: true });
    let hits = 0;
    menu.on('mousedown', function () { hits++; });
    const ub = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });

    // Deterministic scroll position (the offset state Blessed's layout reads).
    function scrollBase(n) {
      scroller.childBase = n;
      scroller.childOffset = 0;
    }

    scrollBase(9); // anchor content y 9 - base 9 = 0: fully visible (rows 0-1)
    s.render();
    check.equal(anchor.lpos.yi, 0, 'vis-scroll: base=9 anchor top at viewport row 0');
    check.equal(anchor.lpos.yl, 2, 'vis-scroll: base=9 anchor keeps full 2-row rect');
    check.equal(menu.lpos.yi, 2, 'vis-scroll: menu sits at anchor bottom y=2');
    check.equal(rowText(s, 2).slice(menu.lpos.xi, menu.lpos.xi + 4), 'MENU', 'vis-scroll: menu cells visible at full anchor');

    scrollBase(10); // anchor raw y -1..1: top row clipped by the scroller
    s.render();
    check.equal(anchor.lpos.yi, 0, 'vis-scroll: base=10 clipped anchor top clamped to 0');
    check.equal(anchor.lpos.yl, 1, 'vis-scroll: base=10 anchor rect excludes the clipped row');
    check(!!anchor.lpos.notop, 'vis-scroll: partial-top clipping flag set');
    check.equal(menu.lpos.yi, 1, 'vis-scroll: menu uses the clipped visible bottom (y=1)');
    check(allText(s).includes('MENU'), 'vis-scroll: menu remains visible while anchor partial');

    scrollBase(11); // anchor raw y -2..0: completely above the viewport
    s.render();
    check(!anchor.lpos, 'vis-scroll: base=11 anchor fully clipped has no lpos');
    check(!menu.lpos, 'vis-scroll: menu suppressed when anchor fully clipped');
    check(!allText(s).includes('MENU'), 'vis-scroll: no MENU pixels when anchor fully clipped');
    click(s, 0, 1);
    check.equal(hits, 0, 'vis-scroll: no menu mouse hit while fully clipped');

    scrollBase(10); // back to partial
    s.render();
    check(!!menu.lpos && allText(s).includes('MENU'), 'vis-scroll: menu recovers at partial scroll');
    check.equal(menu.lpos.yi, 1, 'vis-scroll: recovered partial position y=1');

    scrollBase(9); // back to full
    s.render();
    check.equal(menu.lpos.yi, 2, 'vis-scroll: menu returns to full position y=2');
    click(s, menu.lpos.xi + 1, menu.lpos.yi);
    check.equal(hits, 1, 'vis-scroll: menu click works after scroll recovery');

    ub();
  } finally {
    scroll.close();
  }

  // --- The menu is clipped only by the Screen, never by the anchor ancestor. ---
  const clip = createScreen(24, 10);
  try {
    const s = clip.screen;
    const scroller = blessed.box({ parent: s, left: 0, top: 0, width: 20, height: 8, scrollable: true });
    const rightAnchor = blessed.box({ parent: scroller, left: 15, top: 0, width: 10, height: 1, content: 'RIGHT' });
    const menu = blessed.box({ parent: s, width: 8, height: 1, content: 'MENUXXXX' });
    const ub = s.anchorOverlay(menu, rightAnchor, { side: 'bottom', gap: 0 });
    s.render();
    check.equal(rightAnchor.lpos.xi, 15, 'vis-clipx: anchor left preserved at 15');
    check.equal(rightAnchor.lpos.xl, 20, 'vis-clipx: anchor rect right edge clipped to scroller (20)');
    check.equal(menu.lpos.xi, 15, 'vis-clipx: menu aligns to clipped anchor left 15');
    check.equal(menu.lpos.xl, 23, 'vis-clipx: menu outer frame extends to x=23 inside the 24-col screen');
    check.equal(rowText(s, menu.lpos.yi).slice(20, 23), 'XXX',
      'vis-clipx: menu characters at cols 20-22 are drawn outside the scroll ancestor');
    ub();
  } finally {
    clip.close();
  }

  // --- Nested Layout inside a scrolling Box: the menu must track the
  // anchor's real (each-frame) lpos through the Layout/scroll interaction. ---
  const mix = createScreen(30, 14);
  try {
    const s = mix.screen;
    const scroller = blessed.box({ parent: s, left: 0, top: 0, width: 24, height: 8, scrollable: true });
    const deck = blessed.layout({ parent: scroller, left: 0, top: 0, width: 22, height: 20, layout: 'inline' });
    const mixCards = [];
    for (let i = 0; i < 10; i++) {
      mixCards.push(blessed.box({ parent: deck, width: 10, height: 2, content: 'MIXC' + i }));
    }
    const mixAnchor = mixCards[1];
    const mixMenu = blessed.box({ parent: s, width: 6, height: 1, content: 'MIX', mouse: true });
    let mixHits = 0;
    mixMenu.on('mousedown', function () { mixHits++; });
    const ubMix = s.anchorOverlay(mixMenu, mixAnchor, { side: 'bottom', gap: 0 });
    s.render();

    let sawPartial = false;
    let sawGone = false;
    for (let b = 0; b <= 10; b++) {
      scroller.childBase = b;
      scroller.childOffset = 0;
      s.render();
      if (mixAnchor.lpos) {
        check(!!mixMenu.lpos, 'vis-mix b=' + b + ': menu present while anchor has rect');
        check.equal(mixMenu.lpos.yi, mixAnchor.lpos.yl, 'vis-mix b=' + b + ': menu top equals anchor visible bottom');
        check.equal(mixMenu.lpos.xi, mixAnchor.lpos.xi, 'vis-mix b=' + b + ': menu left equals anchor visible left');
        if (mixAnchor.lpos.notop || mixAnchor.lpos.nobot) sawPartial = true;
      } else {
        sawGone = true;
        check(!mixMenu.lpos, 'vis-mix b=' + b + ': menu suppressed when anchor rect is gone');
        check(allText(s).indexOf('MIX') === -1, 'vis-mix b=' + b + ': no MIX pixels while anchor clipped away');
      }
    }
    check(sawPartial, 'vis-mix: sweep encountered a partially clipped anchor');
    check(sawGone, 'vis-mix: sweep encountered a fully clipped anchor');

    scroller.childBase = 0;
    scroller.childOffset = 0;
    s.render();
    check(!!mixMenu.lpos && allText(s).indexOf('MIX') !== -1, 'vis-mix: menu recovers after scroll back to top');
    click(s, mixMenu.lpos.xi + 1, mixMenu.lpos.yi);
    check.equal(mixHits, 1, 'vis-mix: menu click works after recovery');
    ubMix();
  } finally {
    mix.close();
  }

  // --- Anchor detach and re-attach to the same Screen restores the menu. ---
  const detach = createScreen(24, 10);
  try {
    const s = detach.screen;
    const panel = blessed.layout({ parent: s, left: 2, top: 2, width: 18, height: 6 });
    const anchor = blessed.box({ parent: panel, width: 8, height: 2, content: 'TICKET' });
    const menu = blessed.box({ parent: s, width: 5, height: 1, content: 'MENU', mouse: true });
    let hits = 0;
    menu.on('mousedown', function () { hits++; });
    const ub = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });
    s.render();
    const home = { x: menu.lpos.xi, y: menu.lpos.yi };
    check.deepEqual(home, { x: 2, y: 4 }, 'vis-detach: initial menu home (2,4)');

    anchor.detach();
    s.render();
    check(!!anchor.detached, 'vis-detach: anchor marked detached');
    check(!menu.lpos, 'vis-detach: menu lpos dropped after anchor detach');
    check(!allText(s).includes('MENU'), 'vis-detach: no menu pixels after anchor detach');
    click(s, home.x + 1, home.y);
    check.equal(hits, 0, 'vis-detach: no menu hit after anchor detach');

    panel.append(anchor);
    s.render();
    check(!anchor.detached, 'vis-detach: anchor re-attached');
    check(!!menu.lpos, 'vis-detach: menu lpos restored after re-attach');
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, home, 'vis-detach: menu returns to same spot');
    check(allText(s).includes('MENU'), 'vis-detach: menu pixels restored');
    click(s, home.x + 1, home.y);
    check.equal(hits, 1, 'vis-detach: menu hit restored after re-attach');

    ub();
  } finally {
    detach.close();
  }

  // --- Terminal shrink (with side flip) then grow: no residue, correct move. ---
  const resize = createScreen(30, 12);
  try {
    const s = resize.screen;
    const panel = blessed.layout({ parent: s, left: 1, top: 1, width: 14, height: 8 });
    const items = fixture.items.map(function (item) {
      return blessed.box({ parent: panel, width: item.width, height: item.height, content: item.label, mouse: true });
    });
    const anchor = items[1]; // after width-14 wrap: (1,3)-(13,5)
    const menu = blessed.box({ parent: s, width: 8, height: 2, content: 'ACTIONS', mouse: true });
    const ub = s.anchorOverlay(menu, anchor, { side: 'bottom', gap: 0 });
    s.render();
    check.equal(rowText(s, 5).slice(1, 8), 'ACTIONS', 'vis-resize: initial menu at wrapped spot row 5');
    check.equal(allText(s).split('ACTIONS').length - 1, 1, 'vis-resize: one ACTIONS before resize');

    resize.resize(12, 6); // Program resize -> Screen alloc()+render() with bindings
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, { x: 1, y: 1 },
      'vis-resize: shrunk height makes preferred bottom fail and top fit -> flip to (1,1)');
    s.render();
    check.deepEqual({ x: menu.lpos.xi, y: menu.lpos.yi }, { x: 1, y: 1 },
      'vis-resize: second render keeps flipped position');
    check(allText(s).split('ACTIONS').length - 1 <= 1, 'vis-resize: no duplicated menu after shrink');

    resize.resize(30, 12);
    s.render();
    check.equal(rowText(s, 5).slice(1, 8), 'ACTIONS', 'vis-resize: regrow restores menu at row 5');
    check.equal(allText(s).split('ACTIONS').length - 1, 1, 'vis-resize: exactly one ACTIONS after regrow');

    ub();
  } finally {
    resize.close();
  }
};

/* ------------------------------------------------------------------ */
/* stacking: paint order, binding order, mouse hit order                 */
/* ------------------------------------------------------------------ */

cases.stacking = async function stacking(check) {
  const io = createScreen(30, 12);
  try {
    const s = io.screen;

    // Ordinary component underneath the overlapping menus.
    const under = blessed.box({ parent: s, left: 0, top: 1, width: 12, height: 2, content: 'BASE', mouse: true });
    let underHits = 0;
    under.on('mousedown', function () { underHits++; });

    const anchorA = blessed.box({ parent: s, left: 0, top: 0, width: 4, height: 1, content: 'A1' });
    const anchorB = blessed.box({ parent: s, left: 3, top: 0, width: 4, height: 1, content: 'A2' });

    // Manual spots are far away; binding drives them onto the anchors.
    const m1 = blessed.box({ parent: s, left: 24, top: 9, width: 6, height: 2, content: 'M1', mouse: true });
    const m2 = blessed.box({ parent: s, left: 22, top: 9, width: 6, height: 2, content: 'M2', mouse: true });
    let h1 = 0, h2 = 0;
    m1.on('mousedown', function () { h1++; });
    m2.on('mousedown', function () { h2++; });

    const ub1 = s.anchorOverlay(m1, anchorA, { side: 'bottom', gap: 0 }); // -> (0,1)
    const ub2 = s.anchorOverlay(m2, anchorB, { side: 'bottom', gap: 0 }); // -> (3,1)
    s.render();

    check.deepEqual({ x: m1.lpos.xi, y: m1.lpos.yi }, { x: 0, y: 1 }, 'stack: m1 placed at (0,1)');
    check.deepEqual({ x: m2.lpos.xi, y: m2.lpos.yi }, { x: 3, y: 1 }, 'stack: m2 placed at (3,1)');
    check(m1.index < m2.index, 'stack: later binding gets higher paint/hit index');

    // Overlap columns 3-5 on row 1: the later binding m2 paints last.
    check.equal(rowText(s, 1).slice(3, 5), 'M2', 'stack: later overlay characters win the overlap');
    check.equal(rowText(s, 1)[4], '2', 'stack: overlap cell belongs to top overlay');
    check.equal(rowText(s, 1).slice(0, 2), 'M1', 'stack: lower overlay still visible on its own columns');

    click(s, 4, 1); // inside both menus and the BASE box
    check.equal(h2, 1, 'stack: top overlay receives the overlapping mousedown');
    check.equal(h1, 0, 'stack: lower overlay does not receive the overlap click');
    check.equal(underHits, 0, 'stack: ordinary component under overlays does not receive it');

    click(s, 0, 1); // m1-only column
    check.equal(h1, 1, 'stack: lower overlay receives clicks on its exclusive area');

    // Rebinding m1 makes its newest binding the last in order -> m1 on top.
    const ub1Rebound = s.anchorOverlay(m1, anchorA, { side: 'bottom', gap: 0 });
    s.render();
    check(m1.index > m2.index, 'stack: rebound overlay gets the highest index');
    check.equal(rowText(s, 1).slice(0, 2), 'M1', 'stack: rebound m1 repaints its label');
    click(s, 4, 1);
    check.equal(h1, 2, 'stack: rebound overlay now wins the overlap click');
    check.equal(h2, 1, 'stack: previous top overlay loses the overlap');

    // Unbind m2: it returns to its manual spot; the overlap clears to the
    // remaining top menu / ordinary tree and clicks reach m1 only.
    ub2();
    s.render();
    check.deepEqual({ x: m2.lpos.xi, y: m2.lpos.yi }, { x: 22, y: 9 }, 'stack: unbound m2 restores manual position (22,9)');
    check.equal(rowText(s, 9).slice(22, 24), 'M2', 'stack: unbound m2 painted at its manual spot');
    check.equal(rowText(s, 1).slice(3, 9).replace(/ /g, ''), '', 'stack: old m2 overlap region cleared');
    click(s, 4, 1);
    check.equal(h1, 3, 'stack: remaining top menu receives overlap after other unbound');
    check.equal(h2, 1, 'stack: unbound menu no longer receives overlap events');

    ub1Rebound();
    ub1(); // stale first unbind of m1 (superseded) must be a no-op
    s.render();
    check.equal(s._anchorBindings.length, 0, 'stack: all bindings removed');
  } finally {
    io.close();
  }

  // --- Menu children participate in paint and hit order like the picture. ---
  const childIo = createScreen(24, 10);
  try {
    const s = childIo.screen;
    const anchor = blessed.box({ parent: s, left: 0, top: 0, width: 3, height: 1, content: 'A' });
    const bottom = blessed.box({ parent: s, width: 8, height: 2, content: 'BOT', mouse: true });
    let bottomHits = 0;
    bottom.on('mousedown', function () { bottomHits++; });

    const top = blessed.box({ parent: s, width: 8, height: 2, mouse: true });
    const btn = blessed.box({ parent: top, left: 0, top: 0, width: 6, height: 1, content: 'BTN', mouse: true });
    let btnHits = 0, topHits = 0;
    btn.on('mousedown', function () { btnHits++; });
    top.on('mousedown', function () { topHits++; });

    const ubBottom = s.anchorOverlay(bottom, anchor, { side: 'bottom', gap: 0 });
    const ubTop = s.anchorOverlay(top, anchor, { side: 'bottom', gap: 0 });
    s.render();

    check.deepEqual({ x: top.lpos.xi, y: top.lpos.yi }, { x: 0, y: 1 }, 'stack-child: top menu placed at (0,1)');
    check.deepEqual({ x: btn.lpos.xi, y: btn.lpos.yi }, { x: 0, y: 1 }, 'stack-child: child button absolute rect (0,1)');
    check.equal(rowText(s, 1).slice(0, 3), 'BTN', 'stack-child: child button text is the final picture at overlap');

    click(s, 1, 1); // on the child button
    check.equal(btnHits, 1, 'stack-child: child component receives Program mouse event');
    check.equal(topHits, 0, 'stack-child: parent menu does not double-receive the child click');
    check.equal(bottomHits, 0, 'stack-child: lower overlapping menu is blocked');

    click(s, 1, 2); // on the top menu body, below the button
    check.equal(topHits, 1, 'stack-child: menu body receives clicks outside its child');
    check.equal(bottomHits, 0, 'stack-child: lower menu still blocked on body cell');

    // After unbinding the top menu, its subtree leaves the overlay layer and
    // the lower menu becomes the topmost at the shared rectangle.
    ubTop();
    s.render();
    click(s, 1, 1);
    check.equal(bottomHits, 1, 'stack-child: lower menu receives click after top unbound');

    ubBottom();
  } finally {
    childIo.close();
  }
};

module.exports = { cases: cases };

// Allow direct execution for local iteration: node test/anchored-overlay.cjs
if (require.main === module) {
  (async function runLocal() {
    let total = 0;
    const check = function (value, label) {
      total++;
      if (!value) {
        process.exitCode = 1;
        console.error('ASSERT FAIL:', label);
      } else {
        console.log('ok -', label);
      }
    };
    check.equal = function (a, b, label) {
      total++;
      try { assert.equal(a, b); console.log('ok -', label); }
      catch (e) { process.exitCode = 1; console.error('EQUAL FAIL:', label, '\n  expected:', b, '\n  actual:  ', a); }
    };
    check.deepEqual = function (a, b, label) {
      total++;
      try { assert.deepEqual(a, b); console.log('ok -', label); }
      catch (e) { process.exitCode = 1; console.error('DEEP FAIL:', label, '\n', e.message); }
    };
    for (const group of ['frame', 'visibility', 'stacking']) {
      console.log('--- ' + group + ' ---');
      await cases[group](check);
    }
    console.log('LOCAL_RUN_DONE checks=' + total + ' exitCode=' + (process.exitCode || 0));
  })();
}
