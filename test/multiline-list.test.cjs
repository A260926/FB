'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');

const { blessed, createScreen } = require('../support/screen.cjs');

// Read the raw character cells of the screen buffer as strings.
function rows(host, y0, y1, x0, x1) {
  const out = [];
  for (let y = y0; y < y1; y++) {
    let line = '';
    for (let x = x0; x < x1; x++) {
      line += host.screen.lines[y][x][1];
    }
    out.push(line);
  }
  return out;
}

function cell(host, x, y) {
  return host.screen.lines[y][x][1];
}

// Background color index (low 9 bits of the blessed attribute).
function bg(host, x, y) {
  return host.screen.lines[y][x][0] & 0x1ff;
}

function press(host, list, name) {
  list.emit('keypress', '', { name });
  host.screen.render();
}

// Three items whose wrapped heights are exactly 2, 3 and 1 at width 10:
//   item 0: 12 unbroken A's -> 2 wrapped rows (10 + 2)
//   item 1: 12 B's wrapped (2 rows) plus an explicit newline + C (1 row)
//   item 2: a single D
// Cumulative content-row tops are therefore [0, 2, 5], total 6 rows and a
// 4-row content viewport has legal base range [0, 2].
function createCanonical(host, opts) {
  return blessed.list(Object.assign({
    parent: host.screen,
    top: 0,
    left: 0,
    width: 10,
    height: 4,
    items: ['A'.repeat(12), 'B'.repeat(12) + '\nC', 'D'],
    multiline: true,
    keys: true,
    mouse: true,
    style: { selected: { bg: 'blue' } }
  }, opts || {}));
}

test('multiline disabled: one-row list keeps the original behavior', () => {
  const host = createScreen({ columns: 30, rows: 12 });
  try {
    const list = blessed.list({
      parent: host.screen, top: 0, left: 0, width: 12, height: 4,
      items: ['alpha', 'beta', 'gamma', 'delta', 'epsilon', 'zeta'],
      keys: true, mouse: true,
      style: { selected: { bg: 'blue' } }
    });
    list.focus();
    host.screen.render();

    assert.equal(list.multiline, false);
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 1, 1, 1, 1]);
    assert.deepEqual(list.items.map((i, idx) => i.position.top), [0, 1, 2, 3, 4, 5]);
    assert.equal(list.getScrollHeight(), 6);
    assert.equal(list.childBase, 0);
    assert.equal(rows(host, 0, 1, 0, 5)[0], 'alpha');

    press(host, list, 'down');
    assert.equal(list.selected, 1);
    assert.equal(rows(host, 1, 2, 0, 4)[0], 'beta');

    // Real screen mouse dispatch, not a manual select by y coordinate.
    host.click(1, 2);
    assert.equal(list.selected, 2);

    const actions = [];
    list.on('action', (item, index) => actions.push([item, index]));
    list.emit('keypress', '\r', { name: 'enter' });
    assert.deepEqual(actions, [[list.items[2], 2]]);
    assert.equal(rows(host, 2, 3, 0, 5)[0], 'gamma');

    // An explicit newline without multiline still leaves the item at one row.
    const old = list.items[1];
    list.setItem(1, 'first\nsecond');
    host.screen.render();
    assert.equal(old.height, 1);
    assert.equal(list.items[2].rtop, 2);
    assert.equal(list.getScrollHeight(), 6);
    assert.ok(rows(host, 1, 2, 0, 12)[0].startsWith('first'));
    assert.ok(!rows(host, 1, 2, 0, 12)[0].includes('second'));

    list.select(5);
    host.screen.render();
    assert.equal(list.childBase, 2);
    assert.equal(rows(host, 3, 4, 0, 4)[0], 'zeta');
  } finally {
    host.close();
  }
});

test('multiline: wraps to content width with explicit newlines and stacks rows', () => {
  const host = createScreen({ columns: 20, rows: 12 });
  try {
    const list = createCanonical(host);
    list.focus();
    host.screen.render();

    // Item geometry is real screen rows, not item count.
    assert.deepEqual(list.items.map((i) => i.height), [2, 3, 1]);
    assert.deepEqual(list._itemTops, [0, 2, 5]);
    assert.deepEqual(list._itemHeights, [2, 3, 1]);
    assert.equal(list._contentRows, 6);
    assert.equal(list.height - list.iheight, 4);
    assert.equal(list.getScrollHeight(), 6);
    assert.equal(list.childBase, 0);

    // First frame: item 0's two wrapped rows and item 1's first two rows;
    // item 1's explicit C line and item 2 are clipped by the 4-row viewport.
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'AAAAAAAAAA');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'AA        ');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'BBBBBBBBBB');
    assert.equal(rows(host, 3, 4, 0, 10)[0], 'BB        ');
    assert.equal(rows(host, 4, 5, 0, 10)[0].trim(), '');

    // The selected background covers every visible continuation row of the
    // same single item (item 0 is selected, blue bg index 4).
    assert.equal(bg(host, 0, 0), 4);
    assert.equal(bg(host, 0, 1), 4);
    assert.equal(bg(host, 0, 2), 0x1ff); // next item is unselected

    // Down moves one ITEM (not one wrapped row) and scrolls minimally by 1.
    press(host, list, 'down');
    assert.equal(list.selected, 1);
    assert.equal(list.items[list.selected], list.items[1]);
    assert.equal(list.childBase, 1);
    assert.equal(list.childOffset, 1);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'AA        '); // item0 second line
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'BBBBBBBBBB');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'BB        ');
    assert.equal(rows(host, 3, 4, 0, 10)[0], 'C         '); // explicit newline line

    // Down again selects item 2 and scrolls to the legal bottom (6 - 4 = 2).
    press(host, list, 'down');
    assert.equal(list.selected, 2);
    assert.equal(list.childBase, 2);
    assert.equal(list.childOffset, 3);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'BBBBBBBBBB');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'BB        ');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'C         ');
    assert.equal(cell(host, 0, 3), 'D');

    // Up to item 1: it is already fully visible at base 2, so no scroll jump.
    press(host, list, 'up');
    assert.equal(list.selected, 1);
    assert.equal(list.childBase, 2);

    // Up to item 0: scrolls back to its top (base 0).
    press(host, list, 'up');
    assert.equal(list.selected, 0);
    assert.equal(list.childBase, 0);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'AAAAAAAAAA');
  } finally {
    host.close();
  }
});

test('multiline keyboard Enter emits action/select with the single item and index', () => {
  const host = createScreen({ columns: 20, rows: 12 });
  try {
    const list = createCanonical(host);
    list.focus();
    host.screen.render();

    const actions = [];
    const selects = [];
    list.on('action', (item, index) => actions.push({ item, index }));
    list.on('select', (item, index) => selects.push({ item, index }));

    press(host, list, 'down'); // selected 1
    list.emit('keypress', '\r', { name: 'enter' });

    assert.equal(list.selected, 1);
    assert.deepEqual(actions, [{ item: list.items[1], index: 1 }]);
    assert.deepEqual(selects, [{ item: list.items[1], index: 1 }]);

    // Enter on the last item after navigating there.
    press(host, list, 'down'); // selected 2
    list.emit('keypress', '\r', { name: 'enter' });
    assert.deepEqual(actions[1], { item: list.items[2], index: 2 });
    assert.deepEqual(selects[1], { item: list.items[2], index: 2 });
  } finally {
    host.close();
  }
});

test('multiline mouse: any visible continuation row selects the item via screen dispatch', () => {
  const host = createScreen({ columns: 24, rows: 12 });
  try {
    // Offset the list so coordinate math is exercised in absolute screen space.
    const list = createCanonical(host, { top: 1, left: 2 });
    list.focus();
    host.screen.render();

    const actions = [];
    const selects = [];
    list.on('action', (item, index) => actions.push([item, index]));
    list.on('select', (item, index) => selects.push([item, index]));

    // Initial base 0: list occupies screen rows 1..4 (top=1, height=4).
    // Item 1's third line (explicit C, content row 4) would be at y=5 and is
    // clipped; its hit box ends at y=5 exclusive.
    assert.deepEqual([list.items[1].lpos.yi, list.items[1].lpos.yl], [3, 5]);

    // Coordinates outside the list / on the clipped row must not hit anything.
    host.click(4, 0);  // one row above the list
    host.click(15, 2); // right of the list (x range 2..12)
    host.click(4, 5);  // the clipped C continuation, just below the viewport
    assert.equal(list.selected, 0);
    assert.equal(actions.length, 0);
    assert.equal(selects.length, 0);

    // First click on a visible continuation of item 1 (its wrapped 'BB'
    // row at absolute y=4, x=4) selects item 1 only - no action yet.
    host.click(4, 4);
    assert.equal(list.selected, 1);
    assert.equal(actions.length, 0);
    assert.equal(selects.length, 0);
    // The click handler rendered and applied the minimal scroll (base moves
    // from 0 to 1 so item 1's three rows fit).
    assert.equal(list.childBase, 1);

    // After the select-driven scroll all three rows of item 1 are visible at
    // y=2..4 (list origin y=1 plus row offset). Click another continuation
    // (its wrapped second line at y=3); this second click on the
    // now-selected item keeps the legacy events/args.
    host.click(5, 3);
    assert.equal(list.selected, 1);
    assert.deepEqual(actions, [[list.items[1], 1]]);
    assert.deepEqual(selects, [[list.items[1], 1]]);

    // Scroll item 2 into view, then click item 1's rows after scrolling:
    // at base 2 item 1's hit box is screen rows 1..4.
    list.select(2);
    host.screen.render();
    assert.equal(list.childBase, 2);
    assert.deepEqual([list.items[1].lpos.yi, list.items[1].lpos.yl], [1, 4]);
    host.click(4, 2); // item 1's first wrapped row now at y=2
    assert.equal(list.selected, 1);
    assert.equal(actions.length, 1); // the earlier second-click action only
  } finally {
    host.close();
  }
});

test('multiline scroll range and scrollbar reflect total screen rows; tall item pins first row', () => {
  const host = createScreen({ columns: 24, rows: 12 });
  try {
    const list = createCanonical(host, { scrollbar: { ch: '#' } });
    list.focus();
    host.screen.render();

    assert.equal(list.getScrollHeight(), 6);
    assert.equal(list.getScrollHeight() - (list.height - list.iheight), 2);

    list.select(2);
    host.screen.render();
    assert.equal(list.childBase, 2);
    // Scrollbar column is x = width - 1 = 9; at the legal bottom the single
    // thumb cell ('#') sits on the last content row y=3.
    assert.equal(cell(host, 9, 3), '#');
    assert.notEqual(cell(host, 9, 0), '#');
    assert.notEqual(cell(host, 9, 1), '#');
    assert.notEqual(cell(host, 9, 2), '#');

    // A single item taller than the viewport shows its first line and does
    // not jump around when re-selected.
    const tallHost = createScreen({ columns: 24, rows: 12 });
    let tall;
    try {
      tall = blessed.list({
        parent: tallHost.screen, top: 0, left: 0, width: 12, height: 4,
        items: ['L1\nL2\nL3\nL4\nL5', 'short'],
        multiline: true, keys: true, mouse: false,
        style: { selected: { bg: 'blue' } }
      });
      tall.focus();
      tallHost.screen.render();
      assert.equal(tall.items[0].height, 5);
      assert.equal(tall.childBase, 0);
      assert.deepEqual(rows(tallHost, 0, 4, 0, 12).map((l) => l.trim()),
        ['L1', 'L2', 'L3', 'L4']);

      tall.down();
      tallHost.screen.render();
      assert.equal(tall.selected, 1);
      assert.equal(tall.childBase, 2); // top of 'short' is content row 5
      assert.deepEqual(rows(tallHost, 0, 4, 0, 12).map((l) => l.trim()),
        ['L3', 'L4', 'L5', 'short']);

      tall.up();
      tallHost.screen.render();
      assert.equal(tall.selected, 0);
      assert.equal(tall.childBase, 0); // tall item: first row pinned to top
      assert.equal(rows(tallHost, 0, 1, 0, 12)[0].trim(), 'L1');

      tall.select(0); // idempotent re-select must not move anything
      tallHost.screen.render();
      assert.equal(tall.childBase, 0);
      assert.equal(rows(tallHost, 0, 1, 0, 12)[0].trim(), 'L1');
    } finally {
      tallHost.close();
    }
  } finally {
    host.close();
  }
});

test('multiline content mutations re-stack positions and leave no stale continuation cells', () => {
  const host = createScreen({ columns: 30, rows: 12 });
  try {
    const list = blessed.list({
      parent: host.screen, top: 0, left: 0, width: 10, height: 6,
      items: ['alpha', 'beta', 'gamma'],
      multiline: true, keys: true, mouse: true,
      style: { selected: { bg: 'blue' } }
    });
    list.focus();
    host.screen.render();

    // setItem grows item 0 from one row to two wrapped rows.
    list.setItem(0, 'aaa bbb ccc ddd');
    host.screen.render();
    assert.deepEqual(list.items.map((i) => i.height), [2, 1, 1]);
    assert.deepEqual(list._itemTops, [0, 2, 3]);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'aaa bbb   ');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'ccc ddd   ');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'beta      ');
    assert.equal(rows(host, 3, 4, 0, 10)[0], 'gamma     ');
    // Selection background covers both continuation rows of item 0.
    assert.equal(bg(host, 0, 0), 4);
    assert.equal(bg(host, 0, 1), 4);

    // setItem shrinks it back: old continuation text must be gone and the
    // following items move back up without overlap.
    list.setItem(0, 'alpha');
    host.screen.render();
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 1]);
    assert.deepEqual(list._itemTops, [0, 1, 2]);
    const frame = rows(host, 0, 5, 0, 10).join('\n');
    assert.ok(!frame.includes('ccc'));
    assert.ok(!frame.includes('ddd'));
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'alpha     ');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'beta      ');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'gamma     ');
    assert.equal(bg(host, 0, 1), 0x1ff); // beta row no longer selected bg

    // appendItem adds a wrapped (3-row) item at the end.
    const appended = list.appendItem('long appended text here');
    host.screen.render();
    assert.equal(list.items.length, 4);
    assert.equal(appended.height, 3);
    assert.deepEqual(list._itemTops, [0, 1, 2, 3]);
    assert.equal(list._contentRows, 6);
    assert.equal(list.getScrollHeight(), 6);

    // insertItem at index 0 shifts every existing row offset.
    list.insertItem(0, 'ins one');
    host.screen.render();
    assert.equal(list.items.length, 5);
    const inserted = list.items[0];
    assert.equal(inserted.getContent(), 'ins one');
    assert.equal(inserted.height, 1);
    assert.deepEqual(list._itemTops, [0, 1, 2, 3, 4]);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'ins one   ');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'alpha     ');

    // removeItem drops the element, its clickable registration and re-stacks.
    const removed = list.items[1]; // alpha
    list.removeItem(1);
    host.screen.render();
    assert.equal(list.items.length, 4);
    assert.ok(!list.items.includes(removed));
    assert.ok(!host.screen.clickable.includes(removed));
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 1, 3]);
    assert.deepEqual(list._itemTops, [0, 1, 2, 3]);
    assert.equal(rows(host, 0, 1, 0, 10)[0], 'ins one   ');
    assert.equal(rows(host, 1, 2, 0, 10)[0], 'beta      ');
    assert.equal(rows(host, 2, 3, 0, 10)[0], 'gamma     ');
  } finally {
    host.close();
  }
});

test('multiline width change on next render re-wraps and keeps selected object/index/value', () => {
  const host = createScreen({ columns: 30, rows: 12 });
  try {
    // No explicit width: the list stretches to the screen content width, so
    // a terminal resize changes the wrapping width.
    const list = blessed.list({
      parent: host.screen, top: 0, left: 0, height: 4,
      items: ['A'.repeat(20), 'B'.repeat(20), 'C'],
      multiline: true, keys: true, mouse: true,
      style: { selected: { bg: 'blue' } }
    });
    list.focus();
    host.screen.render();
    assert.equal(list.width, 30);
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 1]);

    list.select(2); // C at content row 2, all visible in the 4-row viewport
    host.screen.render();
    const selectedObj = list.items[2];
    const selectedValue = list.value;
    assert.equal(list.selected, 2);
    assert.equal(selectedValue, 'C');

    // Shrink the terminal to 12 columns; the support resize emits the normal
    // program resize and renders (plus the helper's follow-up render).
    host.resize(12, 12);

    assert.equal(host.output.columns, 12);
    assert.equal(list.width, 12);
    assert.deepEqual(list.items.map((i) => i.height), [2, 2, 1]);
    assert.deepEqual(list._itemTops, [0, 2, 4]);
    assert.equal(list.selected, 2);
    assert.equal(list.items[2], selectedObj); // same item object retained
    assert.equal(list.value, selectedValue);
    // C now sits at content row 4; minimal scroll puts base at the legal
    // bottom (rows 5 - viewport 4 = 1) so C is the last visible row.
    assert.equal(list.childBase, 1);
    assert.equal(cell(host, 0, 3), 'C');
    // With base 1 the viewport starts at item 0's second wrapped row.
    assert.equal(rows(host, 0, 1, 0, 12)[0], 'AAAAAAAA    ');
    assert.equal(rows(host, 1, 2, 0, 12)[0], 'BBBBBBBBBBBB');
    assert.equal(rows(host, 2, 3, 0, 12)[0], 'BBBBBBBB    ');
    assert.equal(rows(host, 3, 4, 0, 12)[0], 'C           ');

    // Growing back restores single-line items and keeps the selection.
    host.resize(30, 12);
    assert.equal(list.width, 30);
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 1]);
    assert.equal(list.selected, 2);
    assert.equal(list.items[2], selectedObj);
    assert.equal(list.value, selectedValue);
  } finally {
    host.close();
  }
});

test('multiline shrink-height list sizes to total rows and stays parent-clipped', () => {
  const host = createScreen({ columns: 30, rows: 12 });
  try {
    const list = blessed.list({
      parent: host.screen, top: 0, left: 0, width: 12, height: 'shrink',
      items: ['A'.repeat(12), 'B'.repeat(12), 'C\nD', 'E'],
      multiline: true, keys: false, mouse: true
    });
    host.screen.render();

    // Total screen rows: 1 + 1 + 2 (explicit newline) + 1 = 5.
    assert.equal(list._contentRows, 5);
    assert.deepEqual(list.items.map((i) => i.height), [1, 1, 2, 1]);
    assert.equal(list.getScrollHeight(), 5);
    // The shrink box's actual rendered height is the total row count.
    assert.equal(list.lpos.yl - list.lpos.yi, 5);
    assert.deepEqual(rows(host, 0, 5, 0, 12).map((l) => l.trimEnd()),
      ['AAAAAAAAAAAA', 'BBBBBBBBBBBB', 'C', 'D', 'E']);

    // A fixed-height bordered parent clips the shrink list: the parent has
    // room for only its 3 interior rows (height 5 + line border).
    const host2 = createScreen({ columns: 30, rows: 12 });
    try {
      const parent = blessed.box({
        parent: host2.screen, top: 0, left: 0, width: 16, height: 5,
        border: { type: 'line' }
      });
      const clipped = blessed.list({
        parent, top: 0, left: 0, width: 12, height: 'shrink',
        items: ['A'.repeat(12), 'B'.repeat(12), 'C'.repeat(12), 'D'.repeat(12)],
        multiline: true, keys: false, mouse: true,
        style: { selected: { bg: 'blue' } }
      });
      host2.screen.render();

      // The first three rows render inside the bordered parent's interior.
      assert.equal(rows(host2, 1, 2, 1, 13)[0], 'AAAAAAAAAAAA');
      assert.equal(rows(host2, 2, 3, 1, 13)[0], 'BBBBBBBBBBBB');
      assert.equal(rows(host2, 3, 4, 1, 13)[0], 'CCCCCCCCCCCC');
      // Row 4 is the parent's bottom border, not the fourth list item.
      assert.equal(cell(host2, 0, 4), '└');
      assert.equal(cell(host2, 1, 4), '─');
      // The overflowing fourth item has no live hit box.
      assert.equal(clipped.items[3].lpos, undefined);
      // A click on the parent's bottom border must not select the overflow item.
      host2.click(2, 4);
      assert.equal(clipped.selected, 0);
    } finally {
      host2.close();
    }
  } finally {
    host.close();
  }
});

test('multiline with border, padding and scrollbar wraps and hits only the content area', () => {
  const host = createScreen({ columns: 40, rows: 20 });
  try {
    const list = blessed.list({
      parent: host.screen, top: 2, left: 3, width: 16, height: 8,
      border: { type: 'line' }, padding: 1, scrollbar: { ch: '#' },
      items: ['0123456789ABCDEFGHIJ', 'short', 'wrap me please now ok'],
      multiline: true, keys: true, mouse: true,
      style: { selected: { bg: 'blue' } }
    });
    list.focus();
    host.screen.render();

    // Actual content width = 16 - 2 border - 2 padding - 1 scrollbar = 11.
    assert.equal(list.ileft, 2);
    assert.equal(list.iright, 2);
    assert.equal(list.itop, 2);
    assert.equal(list.ibottom, 2);
    assert.equal(list.items[0].width, 11);
    assert.deepEqual(
      list.items[0]._clines.map((l) => l.replace(/\x1b\[[\d;]*m/g, '')),
      ['0123456789A', 'BCDEFGHIJ']
    );
    assert.deepEqual(list.items.map((i) => i.height), [2, 1, 3]);
    assert.deepEqual(list._itemTops, [0, 2, 3]);
    assert.equal(list.getScrollHeight(), 6);

    // Exact rendered rows: border | padding | wrapped text | scrollbar /
    // padding | border. The thumb '#' is on the first content row at base 0.
    assert.equal(rows(host, 4, 5, 3, 19)[0], '│ 0123456789A# │');
    assert.equal(rows(host, 5, 6, 3, 19)[0], '│ BCDEFGHIJ    │');
    assert.equal(rows(host, 5, 6, 5, 14)[0], 'BCDEFGHIJ');
    assert.equal(cell(host, 16, 4), '#');
    assert.notEqual(cell(host, 16, 5), '#');

    // Item 0's hit box is exactly its clipped content rectangle.
    assert.deepEqual(
      [list.items[0].lpos.xi, list.items[0].lpos.xl,
       list.items[0].lpos.yi, list.items[0].lpos.yl],
      [5, 16, 4, 6]
    );

    const actions = [];
    list.on('action', (item, index) => actions.push(index));

    // Clicks on the top border and the top padding row do not hit items.
    host.click(3, 2); // top-left border corner row
    host.click(4, 3); // padding-top row inside the border
    assert.equal(list.selected, 0);
    assert.equal(actions.length, 0);

    // Click in the right padding / right border column does not hit items.
    host.click(17, 5); // padding-right cell beside item 0's continuation
    host.click(18, 5); // right border
    assert.equal(list.selected, 0);
    assert.equal(actions.length, 0);

    // A click on the second wrapped continuation line inside the content
    // area selects/activates the same single item 0 through screen dispatch.
    host.click(8, 5);
    assert.equal(list.selected, 0);
    assert.deepEqual(actions, [0]);
  } finally {
    host.close();
  }
});
