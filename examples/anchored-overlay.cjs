#!/usr/bin/env node
'use strict';

/**
 * examples/anchored-overlay.cjs
 *
 * A small support-desk console that demonstrates screen.anchorOverlay():
 * the action menu is a direct child Box of the Screen and follows the
 * selected work-order card even when the card lives inside a nested Layout
 * and a scrolling Box.
 *
 *   node examples/anchored-overlay.cjs            interactive TTY mode
 *   node examples/anchored-overlay.cjs --replay    deterministic in-memory replay
 *
 * The replay drives the same operations as the interactive keys/mouse,
 * asserts the resulting menu cells/lpos and Program mouse click results,
 * and prints ANCHOR_DEMO_OK on success.
 */

const assert = require('node:assert/strict');
const blessed = require('../');
const { createScreen, cells, mouse } = require('../task_support/screen.cjs');
const fixture = require('../fixtures/support-desk.json');

const REPLAY = process.argv.includes('--replay');

const WIDE_CARD_X = [0, 12, 24]; // three 12-cell cards per row, adjacent
const COMPACT_CARD_X = 0;
const TICKET_COUNT = 12;

/**
 * Build the demo UI on top of an existing Blessed Screen (real terminal or
 * the in-memory replay screen). Returns the controls used by both modes.
 */
function createDemo(screen) {
  const W = screen.cols;
  const H = screen.rows;

  const state = {
    layout: 'wide',
    events: [],
    scrollBase: 0
  };

  // Top status / title bar (ordinary screen child).
  const header = blessed.box({
    parent: screen,
    left: 0,
    top: 0,
    width: W,
    height: 1,
    content: ' Support Desk  -  anchored action menu follows the ticket',
    tags: false
  });

  // Bottom key help.
  const footer = blessed.box({
    parent: screen,
    left: 0,
    top: H - 1,
    width: W,
    height: 1,
    content: ' l: wrap layout   j/k: scroll   h: hide ticket   m: hide menu   q: quit',
    tags: false
  });

  // Scrollable work-order list. Ticket cards are direct children with explicit
  // positions so scrolling clipping is applied once and deterministically.
  const list = blessed.box({
    parent: screen,
    left: 1,
    top: 2,
    width: W - 2,
    height: Math.max(6, H - 8),
    scrollable: true,
    mouse: true,
    tags: false
  });

  // Fixture tickets first (normal support-desk data), then extra queue tickets
  // so the compact (one-per-row) arrangement can actually scroll.
  const tickets = fixture.items.map(function (item, i) {
    return blessed.box({
      parent: list,
      width: item.width,
      height: item.height,
      content: '#' + (i + 1) + ' ' + item.label,
      mouse: true,
      tags: false
    });
  });
  const extraLabels = ['delta', 'echo', 'foxtrot', 'golf', 'hotel', 'india', 'juliet', 'kilo', 'lima'];
  const extraCount = TICKET_COUNT - tickets.length;
  for (let i = 0; i < extraCount; i++) {
    tickets.push(blessed.box({
      parent: list,
      width: 12,
      height: 2,
      content: '#' + (tickets.length + 1) + ' ' + extraLabels[i % extraLabels.length],
      mouse: true,
      tags: false
    }));
  }

  // Rewrap the ticket cards: 'wide' packs three per row (matching the
  // fixture Layout geometry), 'compact' stacks one per row. This is the
  // layout operation the menu follows on the next render.
  function arrange(mode) {
    tickets.forEach(function (card, i) {
      if (mode === 'wide') {
        card.position.left = WIDE_CARD_X[i % 3];
        card.position.top = Math.floor(i / 3) * 2;
      } else {
        card.position.left = COMPACT_CARD_X;
        card.position.top = i * 2;
      }
    });
  }
  arrange('wide');

  // The menu: a Screen DIRECT child (never inside the scroll list). It is
  // bound to the middle fixture ticket (beta, tickets[1]).
  const menu = blessed.box({
    parent: screen,
    left: 0,
    top: 0,
    width: 18,
    height: 4,
    content: 'ACTIONS',
    mouse: true,
    tags: false,
    style: { fg: 'white', bg: 'blue' }
  });

  function record(action, btn) {
    state.events.push(action);
    const p = btn && btn.lpos;
    header.setContent(' LAST ACTION: ' + action.toUpperCase()
      + (p ? ' at (' + (p.xi + 2) + ',' + p.yi + ')' : '')
      + '   tickets=' + tickets.length + ' layout=' + state.layout
      + ' scroll=' + list.childBase);
    screen.render();
  }

  const buttons = {};
  const buttonDefs = [
    ['resolve', 1, '[1] RESOLVE'],
    ['transfer', 2, '[2] TRANSFER'],
    ['details', 3, '[3] DETAILS']
  ];
  buttonDefs.forEach(function (def) {
    const name = def[0], top = def[1], label = def[2];
    const btn = blessed.box({
      parent: menu,
      left: 0,
      top: top,
      width: 16,
      height: 1,
      content: label,
      mouse: true,
      tags: false,
      style: { fg: 'black', bg: 'white' }
    });
    btn.on('mousedown', function () { record(name, btn); });
    buttons[name] = btn;
  });

  // The binding itself: lifecycle is owned by the demo; the returned unbind
  // is kept so 'q' / teardown could release it.
  const unbind = screen.anchorOverlay(menu, tickets[1], { side: 'bottom', gap: 0 });

  const app = {
    screen: screen,
    menu: menu,
    list: list,
    anchor: tickets[1],
    tickets: tickets,
    buttons: buttons,
    state: state,
    render: function () { screen.render(); },
    toggleLayout: function () {
      state.layout = state.layout === 'wide' ? 'compact' : 'wide';
      arrange(state.layout);
      // Reset scroll when the rewrap changes content height.
      list.childBase = 0;
      list.childOffset = 0;
      screen.render();
    },
    scrollBy: function (delta) {
      list.childBase += delta;
      list.childOffset = 0;
      list._recalculateIndex();
      state.scrollBase = list.childBase;
      screen.render();
    },
    scrollToBase: function (n) {
      list.childBase = n;
      list.childOffset = 0;
      list._recalculateIndex();
      state.scrollBase = list.childBase;
      screen.render();
    },
    toggleAnchor: function () {
      if (app.anchor.hidden) app.anchor.show();
      else app.anchor.hide();
      screen.render();
    },
    toggleMenu: function () {
      if (menu.hidden) menu.show();
      else menu.hide();
      screen.render();
    },
    clickButton: function (name) {
      const btn = buttons[name];
      const p = btn.lpos;
      assert.ok(p, 'button ' + name + ' has a laid-out rect before click');
      mouse(screen, p.xi + 2, p.yi);
    },
    emitKey: function (name) {
      screen.program.emit('keypress', name, { name: name, full: name });
    },
    quit: function () {
      try { unbind(); } catch (e) { /* already released */ }
      screen.destroy();
    }
  };

  // Keyboard operations (real terminal keys and replay Program events share
  // this path).
  screen.on('keypress', function (ch, key) {
    const name = key && key.name ? key.name : ch;
    if (name === 'l') app.toggleLayout();
    else if (name === 'j' || name === 'down') app.scrollBy(1);
    else if (name === 'k' || name === 'up') app.scrollBy(-1);
    else if (name === 'h') app.toggleAnchor();
    else if (name === 'm') app.toggleMenu();
    else if (name === 'q' || name === 'C-c') app.quit();
  });

  return app;
}

/**
 * Deterministic replay over the in-memory terminal stream.
 */
function replay() {
  const io = createScreen(46, 20);
  let steps = 0;
  function step(cond, label) {
    assert.ok(cond, 'REPLAY ASSERT FAILED: ' + label);
    steps++;
    console.log('replay ok - ' + label);
  }

  try {
    const app = createDemo(io.screen);
    const s = io.screen;
    const row = function (y) { return cells(s)[y] || ''; };
    const all = function () { return cells(s).join('\n'); };

    app.render();

    // --- Initial wide layout: beta ticket at (13,2)-(25,4), menu below. ---
    step(app.menu.lpos.xi === 13 && app.menu.lpos.yi === 4,
      'wide: menu follows beta to (13,4), got (' + app.menu.lpos.xi + ',' + app.menu.lpos.yi + ')');
    step(row(4).slice(13, 20) === 'ACTIONS', 'wide: ACTIONS title drawn at menu row 4');
    step(app.buttons.resolve.lpos.yi === 5 && app.buttons.resolve.lpos.xi === 13,
      'wide: resolve child button at (13,5)');
    step(row(5).slice(13, 24).indexOf('[1] RESOLVE') === 0, 'wide: resolve label visible');

    // Real Program mouse event on the resolve button -> click result.
    app.clickButton('resolve');
    step(JSON.stringify(app.state.events) === JSON.stringify(['resolve']),
      'mouse: resolve click recorded, events=' + app.state.events.join(','));
    step(row(0).indexOf('RESOLVE') !== -1, 'mouse: status bar reports the resolve action');

    // --- Layout operation via a real Program keypress ('l') -> compact wrap. ---
    app.emitKey('l');
    step(app.state.layout === 'compact', 'key l: layout switched to compact');
    step(app.menu.lpos.xi === 1 && app.menu.lpos.yi === 6,
      'compact: menu follows rewrapped beta to (1,6), got (' + app.menu.lpos.xi + ',' + app.menu.lpos.yi + ')');
    step(row(6).slice(1, 8) === 'ACTIONS', 'compact: ACTIONS redrawn at new menu row 6');
    step(row(4).slice(13, 20).trim() === '', 'compact: old wide menu title region row 4 cols 13-19 cleared');
    step(all().split('ACTIONS').length - 1 === 1, 'compact: exactly one ACTIONS on the screen');

    // Click transfer at the new position.
    app.clickButton('transfer');
    step(JSON.stringify(app.state.events) === JSON.stringify(['resolve', 'transfer']),
      'mouse: transfer click recorded after layout move');
    step(row(0).indexOf('TRANSFER') !== -1, 'mouse: status bar reports transfer');

    // --- Scroll operation: three j presses -> anchor partially clipped. ---
    app.emitKey('j');
    app.emitKey('j');
    app.emitKey('j');
    step(app.list.childBase === 3, 'scroll: three j presses reach childBase=3, got ' + app.list.childBase);
    step(app.anchor.lpos.yi === 2 && app.anchor.lpos.yl === 3 && !!app.anchor.lpos.notop,
      'scroll: beta visible rect is the clipped sliver y2..3, got ' + JSON.stringify(app.anchor.lpos));
    step(app.menu.lpos.yi === 3 && app.menu.lpos.xi === 1,
      'scroll: menu follows clipped anchor bottom to y=3, got y=' + app.menu.lpos.yi);
    step(row(3).slice(1, 8) === 'ACTIONS', 'scroll: menu title at clipped-follow row 3');

    // Menu remains clickable while the anchor is only partially visible.
    app.clickButton('resolve');
    step(app.state.events.length === 3 && app.state.events[2] === 'resolve',
      'mouse: resolve works while anchor partially scrolled');

    // Two more j -> anchor fully scrolled out -> menu and hits disappear.
    app.emitKey('j');
    app.emitKey('j');
    step(app.list.childBase === 5, 'scroll: childBase=5 fully clips beta');
    step(!app.anchor.lpos, 'scroll: anchor lpos removed when fully clipped');
    step(!app.menu.lpos, 'scroll: menu lpos removed when anchor fully clipped');
    step(all().indexOf('ACTIONS') === -1, 'scroll: no ACTIONS pixels while anchor fully clipped');
    const eventsBeforeGhostClick = app.state.events.length;
    mouse(s, 3, 4); // old resolve area; must not trigger any menu action
    step(app.state.events.length === eventsBeforeGhostClick,
      'mouse: click at vanished menu location hits nothing');

    // Scroll back to top -> menu recovers.
    for (let i = 0; i < 5; i++) app.emitKey('k');
    step(app.list.childBase === 0, 'scroll: k presses return to childBase=0');
    step(!!app.menu.lpos && app.menu.lpos.yi === 6, 'scroll: menu restored to compact home y=6');
    step(row(6).slice(1, 8) === 'ACTIONS', 'scroll: ACTIONS restored after scrolling back');

    // --- Hide the anchor ticket via 'h': menu follows it into suppression. ---
    app.emitKey('h');
    step(app.anchor.hidden === true, 'hide: beta ticket hidden');
    step(!app.menu.lpos && all().indexOf('ACTIONS') === -1, 'hide: menu and pixels removed with anchor');
    app.emitKey('h');
    step(app.anchor.hidden === false && !!app.menu.lpos && row(6).slice(1, 8) === 'ACTIONS',
      'hide: showing ticket restores menu at (1,6)');

    // --- Hide the menu itself via 'm'; anchor cycles must not auto-show it. ---
    app.emitKey('m');
    step(app.menu.hidden === true && all().indexOf('ACTIONS') === -1, 'menu: user hidden menu has no pixels');
    app.emitKey('h');
    app.emitKey('h');
    step(app.menu.hidden === true && all().indexOf('ACTIONS') === -1,
      'menu: menu stays hidden across anchor hide/show cycles');
    app.emitKey('m');
    step(app.menu.hidden === false && row(6).slice(1, 8) === 'ACTIONS',
      'menu: explicit m shows the menu again');

    // Final click result on the details button.
    app.clickButton('details');
    assert.deepEqual(app.state.events, ['resolve', 'transfer', 'resolve', 'details'],
      'clicks: full deterministic action sequence');
    steps++;

    // --- Terminal resize shrinks then regrows; no stale/duplicate menu. ---
    io.resize(40, 16);
    app.render();
    step(!!app.menu.lpos && all().split('ACTIONS').length - 1 <= 1,
      'resize: shrunk screen keeps at most one menu');
    io.resize(46, 20);
    app.render();
    step(app.menu.lpos.xi === 1 && app.menu.lpos.yi === 6 && row(6).slice(1, 8) === 'ACTIONS',
      'resize: regrow restores compact menu at (1,6)');
    step(all().split('ACTIONS').length - 1 === 1, 'resize: exactly one ACTIONS after regrow');

    console.log('REPLAY_STEPS=' + steps + ' EVENTS=' + app.state.events.join('>'));
    console.log('ANCHOR_DEMO_OK');
  } finally {
    io.close();
  }
}

function interactive() {
  // Respect a real terminal's TERM, but fall back to the vendored
  // xterm-256color terminfo when TERM is missing or the dumb fallback.
  const term = process.env.TERM && process.env.TERM !== 'dumb'
    ? process.env.TERM
    : 'xterm-256color';
  const screen = blessed.screen({
    input: process.stdin,
    output: process.stdout,
    terminal: term,
    smartCSR: false,
    autoPadding: true,
    fullUnicode: false,
    warnings: false
  });
  const app = createDemo(screen);
  screen.render();

  // Safety net: leave the alternate screen and exit on Ctrl-C / SIGTERM.
  process.on('SIGINT', function () { app.quit(); process.exit(0); });
  process.on('SIGTERM', function () { app.quit(); process.exit(0); });
}

module.exports = { createDemo: createDemo, replay: replay };

if (require.main === module) {
  if (REPLAY) {
    try {
      replay();
    } catch (e) {
      console.error(e && e.stack ? e.stack : e);
      process.exitCode = 1;
    }
  } else {
    interactive();
  }
}
