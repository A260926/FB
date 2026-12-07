/**
 * width-policy.test.cjs - per-screen column width override coverage
 *
 * Drives real Screen/Box/Textarea instances over the in-memory streams from
 * task_support/screen.cjs. Keyboard input and resizes go through Program's
 * own entry points.
 */

const { describe, it, after } = require('node:test');
const assert = require('node:assert/strict');
const { PassThrough, Writable } = require('node:stream');

const blessed = require('..');
const { openScreen } = require('../task_support/screen.cjs');
const fixture = require('../fixtures/width-policies.json');

const tick = () => new Promise(resolve => setImmediate(resolve));
const CUSTOM = fixture.policies[1]; // { '·': 2, 'Ω': 2, '😀': 2, '中': 1 }

function snapshot(screen) {
  return screen.lines.map(row => row.map(cell => [cell[0], cell[1]]));
}

// Build a fresh screen with the same geometry/policy as a live one so the
// live screen can be proven equivalent to building it from scratch.
function buildFresh(cols, rows, table, content) {
  const env = openScreen(cols, rows);
  if (table && Object.keys(table).length) {
    env.screen.setWidthOverrides(table);
  }
  blessed.box({
    parent: env.screen,
    left: 0,
    top: 0,
    width: '100%',
    height: rows,
    border: 'line',
    tags: true,
    content: content
  });
  env.screen.render();
  return env;
}

function plainScreen(fullUnicode) {
  const output = Object.assign(
    new Writable({ write(chunk, encoding, done) { done(); } }),
    { columns: 16, rows: 6, isTTY: true }
  );
  return blessed.screen({
    input: new PassThrough(),
    output: output,
    terminal: 'xterm-256color',
    forceUnicode: fullUnicode,
    fullUnicode: fullUnicode,
    resizeTimeout: 0,
    smartCSR: false,
    warnings: false
  });
}

describe('width_table', () => {
  const env = openScreen(16, 8);
  const screen = env.screen;

  after(() => env.close());

  it('measures default widths, empty strings and combining marks', () => {
    assert.equal(screen.charWidth(''), 0);
    assert.equal(screen.strWidth(''), 0);
    assert.equal(screen.charWidth('·'), 1);
    assert.equal(screen.charWidth('Ω'), 1);
    assert.equal(screen.charWidth('中'), 2);
    assert.equal(screen.charWidth('😀'), 1);
    // first complete code point only; the combining accent is zero width.
    assert.equal(screen.charWidth('éx'), 1);
    assert.equal(screen.strWidth('A·中'), 4);
    assert.equal(screen.strWidth('{red-fg}A·{/red-fg}'), 2);
    assert.equal(screen.strWidth('A\x01B'), 2);
  });

  it('applies overrides while keeping unlisted characters on defaults', () => {
    const returned = screen.setWidthOverrides(CUSTOM);
    assert.equal(returned, screen);
    assert.equal(screen.charWidth('·'), 2);
    assert.equal(screen.charWidth('Ω'), 2);
    assert.equal(screen.charWidth('😀'), 2);
    assert.equal(screen.charWidth('中'), 1);
    assert.equal(screen.charWidth('X'), 1);
    assert.equal(screen.charWidth('é'), 1);
    assert.equal(screen.strWidth('A·X ΩY 😀Z 中é'), 15);
    assert.deepEqual(screen.getWidthOverrides(), CUSTOM);
  });

  it('returns detached copies and never aliases caller objects', () => {
    const copy = screen.getWidthOverrides();
    copy['·'] = 1;
    copy['Z'] = 2;
    assert.equal(screen.getWidthOverrides()['·'], 2);
    assert.equal('Z' in screen.getWidthOverrides(), false);

    const input = { '·': 2 };
    screen.setWidthOverrides(input);
    input['·'] = 1;
    input.extra = 2;
    assert.deepEqual(screen.getWidthOverrides(), { '·': 2 });
  });

  it('rejects malformed tables and values with TypeError', () => {
    const badTables = [null, undefined, [], new Map(), 'x', 42];
    for (const table of badTables) {
      assert.throws(() => screen.setWidthOverrides(table), TypeError);
    }
    class WeirdObject {}
    assert.throws(() => screen.setWidthOverrides(new WeirdObject()), TypeError);

    const badKeys = [
      { 'ab': 1 },            // multiple characters
      { 'Á': 1 },       // base plus combining mark
      { '\u0001': 1 },        // C0 control
      { '\t': 1 },            // tab
      { '\u007f': 1 },        // DEL
      { '́': 1 },        // combining mark
      { '\uD800': 1 },        // lone high surrogate
      { '\uDEAD': 1 },        // lone low surrogate
      { '😀X': 1 }            // astral scalar plus another char
    ];
    for (const table of badKeys) {
      assert.throws(() => screen.setWidthOverrides(table), TypeError);
    }

    const badValues = [0, 3, '1', null, 1.5, NaN, true];
    for (const value of badValues) {
      assert.throws(() => screen.setWidthOverrides({ A: value }), TypeError);
    }
  });

  it('validates the whole table before touching state', () => {
    screen.setWidthOverrides({ '·': 2 });
    const events = [];
    screen.on('widthchange', t => events.push(t));
    assert.throws(
      () => screen.setWidthOverrides({ 'Ω': 2, '\t': 1 }),
      TypeError
    );
    assert.deepEqual(screen.getWidthOverrides(), { '·': 2 });
    assert.equal(events.length, 0);
    assert.equal(screen.charWidth('Ω'), 1);
    screen.removeAllListeners('widthchange');
  });

  it('restores defaults with an empty table and gates on fullUnicode', () => {
    screen.setWidthOverrides({});
    assert.deepEqual(screen.getWidthOverrides(), {});
    assert.equal(screen.charWidth('中'), 2);
    assert.equal(screen.charWidth('·'), 1);

    const limited = plainScreen(false);
    assert.throws(
      () => limited.setWidthOverrides({ A: 1 }),
      TypeError
    );
    assert.doesNotThrow(() => limited.setWidthOverrides({}));
    assert.deepEqual(limited.getWidthOverrides(), {});
    limited.destroy();

    const unicodeScreen = plainScreen(true);
    assert.doesNotThrow(() => unicodeScreen.setWidthOverrides({ A: 2 }));
    unicodeScreen.destroy();
  });

  it('accepts widthOverrides as a constructor option', () => {
    const made = plainScreen(true);
    made.destroy();
    const output = Object.assign(
      new Writable({ write(chunk, encoding, done) { done(); } }),
      { columns: 16, rows: 6, isTTY: true }
    );
    const withOption = blessed.screen({
      input: new PassThrough(),
      output,
      terminal: 'xterm-256color',
      forceUnicode: true,
      fullUnicode: true,
      resizeTimeout: 0,
      warnings: false,
      widthOverrides: CUSTOM
    });
    assert.deepEqual(withOption.getWidthOverrides(), CUSTOM);
    assert.equal(withOption.charWidth('中'), 1);
    withOption.destroy();
  });

  it('keeps blessed.unicode measurement on the default table', () => {
    screen.setWidthOverrides(CUSTOM);
    assert.equal(blessed.unicode.charWidth('·'), 1);
    assert.equal(blessed.unicode.charWidth('中'), 2);
    assert.equal(blessed.unicode.strWidth('A·中'), 4);
    assert.equal(blessed.unicode.strWidth(''), 0);
    screen.setWidthOverrides({});
    assert.equal(blessed.unicode.charWidth('·'), 1);
  });
});

describe('layout_refresh', () => {
  it('keeps tags, styles and strings while reflowing wide cells', async () => {
    const env = openScreen(20, 8);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 20,
      height: 3,
      border: 'line',
      tags: true,
      style: { fg: 'red' },
      content: '{bold}A·X 中Y{/bold}'
    });
    screen.render();

    screen.setWidthOverrides(CUSTOM);
    screen.render();
    await tick();

    // original content string is untouched; tags compile to escape codes
    // rather than being stripped, and no tag braces leak into the text.
    assert.equal(box.content, '{bold}A·X 中Y{/bold}');
    const text = box.getText();
    assert.ok(!text.includes('{'));
    assert.ok(text.includes('X'));
    assert.ok(text.includes('Y'));
    const row = screen.lines[1];
    const boldFg = row[1][0];
    for (let x = 1; x <= 6; x++) {
      assert.equal(row[x][0], boldFg, 'attribute retained on cell ' + x);
    }

    // · occupies its cell followed by the reserved blank; X is not eaten.
    assert.equal(row[1][1], 'A');
    assert.equal(row[2][1], '·');
    assert.equal(row[3][1], '\x03');
    assert.equal(row[4][1], 'X');
    // 中 is now one column and Y is never swallowed.
    assert.equal(row[6][1], '中');
    assert.equal(row[7][1], 'Y');

    assert.equal(box.strWidth('A·X 中Y'), 7);
    env.close();
  });

  it('keeps astral scalars in one cell and accents in the first cell', async () => {
    const env = openScreen(20, 6);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 20,
      height: 2,
      content: '😀Z é'
    });
    screen.setWidthOverrides(CUSTOM);
    screen.render();
    await tick();

    const row = screen.lines[0];
    assert.equal(row[0][1], '😀');
    assert.equal(row[1][1], '\x03'); // reserved second column
    assert.equal(row[2][1], 'Z');
    // the combining accent stays attached inside the e cell.
    const accentCell = row.slice(4).find(cell => cell[1].indexOf('é') !== -1);
    assert.ok(accentCell, 'combining accent remains in the base cell');
    assert.equal(screen.charWidth('é'), 1);
    env.close();
  });

  it('re-wraps and re-aligns without geometry changes when the table changes', async () => {
    const env = openScreen(12, 8);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 6,
      height: 3,
      border: 'line',
      content: '·X·Y'
    });
    const center = blessed.box({
      parent: screen,
      left: 0,
      top: 4,
      width: 8,
      height: 1,
      align: 'center',
      content: '·X'
    });
    screen.render();
    const defaultLines = box._clines.slice();
    assert.equal(defaultLines.length, 1);

    screen.setWidthOverrides(CUSTOM);
    screen.render();
    await tick();
    assert.notDeepEqual(box._clines.slice(), defaultLines);
    assert.ok(box._clines.length >= 2, 'wider characters force a soft wrap');
    const inner = 6 - 2;
    for (const line of box._clines) {
      assert.ok(screen.strWidth(line.replace(/\x1b\[[\d;]*m/g, '')) <= inner);
    }

    // centered padding follows the new display width (width 3 -> two pads;
    // default width 2 -> three pads) without any geometry change.
    const leadingPad = row => {
      let n = 0;
      while (row[n] && row[n][1] === ' ') n++;
      return n;
    };
    screen.setWidthOverrides(CUSTOM);
    screen.render();
    const customPad = leadingPad(screen.lines[4]);
    screen.setWidthOverrides({});
    screen.render();
    const defaultPad = leadingPad(screen.lines[4]);
    assert.ok(defaultPad > customPad, 'centering follows the policy widths');

    screen.setWidthOverrides(CUSTOM);
    screen.render();
    assert.deepEqual(box._clines.slice(),
      ['·\x03X', '·\x03Y']);
    screen.setWidthOverrides({});
    screen.render();
    await tick();
    assert.deepEqual(box._clines.slice(), defaultLines);
    env.close();
  });

  it('updates shrink widths on table switches', async () => {
    const env = openScreen(16, 6);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 'shrink',
      height: 1,
      content: '·X'
    });
    screen.render();
    assert.equal(box.lpos.xl - box.lpos.xi, 2);

    screen.setWidthOverrides(CUSTOM);
    screen.render();
    assert.equal(box.lpos.xl - box.lpos.xi, 3);

    screen.setWidthOverrides({});
    screen.render();
    assert.equal(box.lpos.xl - box.lpos.xi, 2);
    env.close();
  });

  it('clears the old placeholder in the output bytes when widths narrow', async () => {
    const env = openScreen(12, 5);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 12,
      height: 3,
      style: { bg: 'cyan' },
      content: '·X'
    });
    screen.setWidthOverrides({ '·': 2 });
    screen.render();
    await tick();
    assert.deepEqual(screen.lines[0].slice(0, 4).map(c => c[1]),
      ['·', '\x03', 'X', ' ']);

    const mark = env.bytes().length;
    screen.setWidthOverrides({});
    screen.render();
    await tick();

    const cells = screen.lines[0].slice(0, 4).map(c => c[1]);
    assert.deepEqual(cells, ['·', 'X', ' ', ' ']);
    // the committed output buffer must also show the cleared placeholder.
    assert.deepEqual(screen.olines[0].slice(0, 4).map(c => c[1]),
      ['·', 'X', ' ', ' ']);
    const diff = env.bytes().slice(mark);
    assert.ok(diff.includes('X'), 'X is re-emitted: ' + JSON.stringify(diff));
    assert.ok(/X\s/.test(diff), 'old second cell is cleared with a space');
    env.close();
  });

  it('restores 中 from width 1 to 2 without swallowing the next char', async () => {
    const env = openScreen(12, 5);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 12,
      height: 2,
      style: { bg: 'red' },
      content: '中Y'
    });
    screen.render();
    const attr = screen.lines[0][0][0];
    assert.deepEqual(screen.lines[0].slice(0, 3).map(c => c[1]),
      ['中', '\x03', 'Y']);

    screen.setWidthOverrides({ '中': 1 });
    screen.render();
    assert.deepEqual(screen.lines[0].slice(0, 3).map(c => c[1]),
      ['中', 'Y', ' ']);

    screen.setWidthOverrides({});
    screen.render();
    await tick();
    assert.deepEqual(screen.lines[0].slice(0, 3).map(c => c[1]),
      ['中', '\x03', 'Y']);
    // no stale background on the restored blank cell.
    for (const cell of screen.lines[0].slice(0, 3)) {
      assert.equal(cell[0], attr);
    }
    env.close();
  });

  it('never overwrites the border when a wide char meets the right edge', async () => {
    const env = openScreen(10, 6);
    const screen = env.screen;
    const box = blessed.box({
      parent: screen,
      left: 0,
      top: 0,
      width: 6,
      height: 4,
      border: 'line',
      content: 'abc·'
    });
    screen.setWidthOverrides({ '·': 2 });
    screen.render();
    await tick();

    // the four border corners and the vertical edges stay intact.
    assert.equal(screen.lines[0][0][1], '┌');
    assert.equal(screen.lines[0][5][1], '┐');
    assert.equal(screen.lines[3][0][1], '└');
    assert.equal(screen.lines[3][5][1], '┘');
    for (const y of [1, 2]) {
      assert.equal(screen.lines[y][0][1], '│');
      assert.equal(screen.lines[y][5][1], '│');
    }
    const shot = screen.screenshot(0, 6, 0, 4);
    assert.ok(!shot.includes('\0'));
    env.close();
  });

  it('emits widthchange exactly once per real change with a detached copy', () => {
    const env = openScreen(10, 4);
    const screen = env.screen;
    let count = 0;
    let payload = null;
    screen.on('widthchange', table => { count++; payload = table; });

    screen.setWidthOverrides(CUSTOM);
    screen.setWidthOverrides({ '😀': 2, '中': 1, 'Ω': 2, '·': 2 });
    assert.equal(count, 1, 'identical content does not renotify');
    assert.deepEqual(payload, CUSTOM);
    payload['·'] = 9;
    assert.equal(screen.getWidthOverrides()['·'], 2);

    screen.setWidthOverrides({});
    assert.equal(count, 2);
    screen.setWidthOverrides({});
    assert.equal(count, 2);
    env.close();
  });
});

describe('screen_isolation', () => {
  it('keeps screen B unchanged through every screen A transition', async () => {
    const content = fixture.content;
    const envA = openScreen(24, 10);
    const envB = openScreen(24, 10);

    blessed.box({
      parent: envA.screen, left: 0, top: 0, width: '100%', height: 10,
      border: 'line', tags: true, content
    });
    blessed.box({
      parent: envB.screen, left: 0, top: 0, width: '100%', height: 10,
      border: 'line', tags: true, content
    });

    let bEvents = 0;
    envB.screen.on('widthchange', () => bEvents++);

    const steps = [
      { cols: 24, rows: 10, table: {} },
      { cols: 24, rows: 10, table: CUSTOM },
      { cols: 14, rows: 10, table: CUSTOM },
      { cols: 10, rows: 10, table: CUSTOM },
      { cols: 24, rows: 10, table: CUSTOM },
      { cols: 24, rows: 10, table: {} }
    ];

    for (const step of steps) {
      if (step.cols !== envA.screen.cols) envA.resize(step.cols, step.rows);
      envA.screen.setWidthOverrides(step.table);
      envA.screen.render();
      // alternate rendering: B must stay byte-identical to a fresh build.
      envB.screen.render();
      await tick();

      const freshA = buildFresh(step.cols, step.rows, step.table, content);
      assert.deepEqual(snapshot(envA.screen), snapshot(freshA.screen),
        'A matches a fresh screen at ' + JSON.stringify(step));
      freshA.close();

      const freshB = buildFresh(24, 10, {}, content);
      assert.deepEqual(snapshot(envB.screen), snapshot(freshB.screen),
        'B stays on the default table');
      freshB.close();

      assert.deepEqual(envB.screen.getWidthOverrides(), {});
    }

    assert.equal(bEvents, 0);
    envA.close();
    envB.close();
  });

  it('keeps B program cursor and cells stable while A toggles and resizes', async () => {
    const envA = openScreen(20, 8);
    const envB = openScreen(20, 8);
    blessed.textarea({
      parent: envA.screen, left: 1, top: 1, width: '90%', height: 6,
      border: 'line', padding: 1, keys: true, value: 'A·X'
    }).focus();
    const bText = blessed.textarea({
      parent: envB.screen, left: 1, top: 1, width: '90%', height: 6,
      border: 'line', padding: 1, keys: true, value: 'A·X'
    });
    bText.focus();

    envA.screen.render();
    envB.screen.render();
    const bSnapshot = snapshot(envB.screen);
    const bCursor = [envB.screen.program.x, envB.screen.program.y];

    envA.screen.setWidthOverrides(CUSTOM);
    envA.resize(12);
    envA.screen.render();
    envB.screen.render();
    await tick();

    envA.screen.setWidthOverrides({});
    envA.resize(20);
    envA.screen.render();
    envB.screen.render();
    await tick();

    assert.deepEqual(snapshot(envB.screen), bSnapshot);
    assert.deepEqual(
      [envB.screen.program.x, envB.screen.program.y],
      bCursor
    );
    assert.equal(envB.screen.charWidth('·'), 1);
    assert.equal(envA.screen.charWidth('·'), 1);

    envA.close();
    envB.close();
  });
});

describe('cursor_resize', () => {
  it('moves the end cursor with the table even without geometry changes', async () => {
    const env = openScreen(20, 8);
    const screen = env.screen;
    const text = blessed.textarea({
      parent: screen, left: 1, top: 1, width: '90%', height: 6,
      border: 'line', padding: 1, keys: true, value: 'ab·'
    });
    text.focus();
    screen.render();
    const defaultCursor = [screen.program.x, screen.program.y];

    screen.setWidthOverrides({ '·': 2 });
    screen.render();
    await tick();
    assert.deepEqual(
      [screen.program.x, screen.program.y],
      [defaultCursor[0] + 1, defaultCursor[1]]
    );

    screen.setWidthOverrides({});
    screen.render();
    await tick();
    assert.deepEqual(
      [screen.program.x, screen.program.y],
      defaultCursor
    );
    env.close();
  });

  it('soft wraps, scrolls and restores on resize with the active table', async () => {
    const env = openScreen(24, 10);
    const screen = env.screen;
    const text = blessed.textarea({
      parent: screen, left: 1, top: 1, width: '90%', height: 8,
      border: 'line', padding: { left: 1, right: 1 }, keys: true,
      value: fixture.content
    });
    text.focus();
    screen.setWidthOverrides(CUSTOM);
    screen.render();
    const wideLines = text._clines.length;

    env.resize(10);
    screen.render();
    assert.ok(text._clines.length > wideLines, 'narrow screen soft-wraps');
    assert.ok(text.childBase >= 0, 'scrolling stays in range');

    // The end cursor follows the last cline measured with the active table.
    const lastCline = text._clines[text._clines.length - 1];
    const expectedX = text.lpos.xi + text.ileft + text.strWidth(lastCline);
    assert.equal(screen.program.x, expectedX);
    assert.ok(screen.program.y >= text.lpos.yi);

    env.resize(24);
    screen.render();
    assert.equal(text._clines.length, wideLines);
    assert.equal(text.getValue(), fixture.content);
    env.close();
  });

  it('keeps accepting end input after reflow and preserves value semantics', async () => {
    const env = openScreen(14, 10);
    const screen = env.screen;
    const text = blessed.textarea({
      parent: screen, left: 1, top: 1, width: '90%', height: 7,
      border: 'line', padding: 1, keys: true, value: 'A·X ΩY'
    });
    text.focus();
    screen.setWidthOverrides(CUSTOM);
    screen.render();

    // Mirror Textarea._updateCursor so the assertion tracks the real rule.
    const endCursor = () => {
      const last = text._clines[text._clines.length - 1];
      const line = Math.max(0, Math.min(
        text._clines.length - 1 - (text.childBase || 0),
        (text.lpos.yl - text.lpos.yi) - text.iheight - 1));
      return [
        text.lpos.xi + text.ileft + text.strWidth(last),
        text.lpos.yi + text.itop + line
      ];
    };

    text.readInput(() => {});
    await tick();

    env.key('z', 'z');
    await tick();
    assert.ok(text.getValue().endsWith('z'));
    assert.deepEqual([screen.program.x, screen.program.y], endCursor());

    env.resize(9);
    screen.render();
    assert.ok(text._clines.length > 1, 'narrow width soft-wraps');
    assert.deepEqual([screen.program.x, screen.program.y], endCursor());
    const wrapped = [screen.program.x, screen.program.y];

    env.key('q', 'q');
    await tick();
    assert.ok(text.getValue().endsWith('q'));
    assert.deepEqual([screen.program.x, screen.program.y], endCursor());
    assert.notDeepEqual([screen.program.x, screen.program.y], wrapped);

    env.key('backspace', '\x7f');
    await tick();
    assert.ok(text.getValue().endsWith('z'));
    assert.deepEqual([screen.program.x, screen.program.y], endCursor());

    // astral characters are removed as one scalar, not one surrogate half.
    env.key('😀', '😀');
    await tick();
    assert.ok(text.getValue().endsWith('😀'));
    env.key('backspace', '\x7f');
    await tick();
    assert.ok(!text.getValue().endsWith('😀'));
    assert.equal(text.getValue().endsWith('\uD83D'), false);

    // escape keeps the existing cancel/action semantics and stops reading.
    let actioned = 'unset';
    let cancelled = 'unset';
    text.on('action', v => { actioned = v; });
    text.on('cancel', v => { cancelled = v; });
    env.key('escape', '\x1b');
    await tick();
    assert.equal(actioned, null);
    assert.equal(cancelled, null);
    assert.equal(text._reading, false);
    env.close();
  });

  it('preserves textbox submit/action payloads under the custom table', async () => {
    const env = openScreen(20, 6);
    const screen = env.screen;
    const box = blessed.textbox({
      parent: screen, left: 1, top: 1, width: 16, height: 3,
      border: 'line', keys: true, value: 'Ω·'
    });
    box.focus();
    screen.setWidthOverrides(CUSTOM);
    screen.render();

    let submitted = null;
    let actioned = null;
    box.on('submit', v => { submitted = v; });
    box.on('action', v => { actioned = v; });

    box.readInput(() => {});
    await tick();
    screen.program.emit('keypress', '\r', {
      name: 'enter', full: 'enter', ctrl: false, meta: false, shift: false
    });
    await tick();

    assert.equal(submitted, 'Ω·');
    assert.equal(actioned, 'Ω·');
    assert.equal(box.getValue(), 'Ω·');
    env.close();
  });
});
