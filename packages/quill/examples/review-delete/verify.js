/*
 * Real-Chrome verification for the review-delete example/module.
 *
 * Launches the system Google Chrome (override with REVIEW_CHROME_PATH),
 * loads examples/review-delete/index.html over file:// (no dev server /
 * local port binding needed), runs model-level scenarios in page context
 * and drives trusted keyboard events through Playwright.
 *
 * Usage: node examples/review-delete/verify.mjs
 */
import { chromium } from 'playwright';
import { fileURLToPath } from 'node:url';
import { dirname, resolve } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const pageUrl = 'file://' + resolve(here, 'index.html');
const chromePath =
  process.env.REVIEW_CHROME_PATH ||
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';

const results = [];
function check(name, condition, detail = '') {
  results.push({ name, ok: !!condition, detail: String(detail) });
  console.log(`${condition ? 'PASS' : 'FAIL'}  ${name}${detail ? `  :: ${detail}` : ''}`);
}

const browser = await chromium.launch({
  executablePath: chromePath,
  headless: true,
  args: ['--no-first-run', '--no-default-browser-check', '--disable-extensions'],
});
const page = await browser.newPage();
const consoleErrors = [];
page.on('console', (msg) => {
  if (msg.type() === 'error') consoleErrors.push(msg.text());
});
page.on('pageerror', (err) => consoleErrors.push(String(err)));

await page.goto(pageUrl, { waitUntil: 'load' });
await page.waitForFunction(() => !!window.RDDemo && !!window.RDDemo.rdA, null, {
  timeout: 15000,
});

/* ---------------- Phase 1: model / API scenarios in real Chrome ------- */

const apiReport = await page.evaluate(async () => {
  const { Quill, quillA: q, rdA: rd, PNG } = window.RDDemo;
  const out = [];
  const check = (name, cond, detail) => out.push({ name, ok: !!cond, detail: detail ?? '' });
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

  // Clean slate.
  q.setContents([{ insert: 'abcdefghij' }, { insert: '\n' }]);
  q.history.clear();
  // Module state may still hold ids from page load; reset via reject/accept
  // is not needed because the fresh full replace reconciles them away.
  await sleep(0);
  check('fresh doc has no items', rd.getItems().length === 0, rd.getItems().length);

  // --- staging text + inline embed on the real document ---------------
  q.setContents([
    { insert: 'Alpha ' },
    { insert: { image: PNG } },
    { insert: 'Beta' },
    { insert: '\n' },
  ]);
  const t1 = rd.stageRange(0, 6);
  const t2 = rd.stageRange(6, 1);
  check('two items get distinct ids', t1.id === 'rd_1' && t2.id === 'rd_2', `${t1.id},${t2.id}`);
  check('content still fully present', q.getText() === 'Alpha Beta\n', JSON.stringify(q.getText()));
  const alphaOp = q.getContents().ops.find((o) => typeof o.insert === 'string' && o.insert.includes('Alpha'));
  check('marker is a Delta attribute on real text', alphaOp?.attributes?.['review-delete'] === 'rd_1');
  const imgMarker = q.root.querySelector('[data-rd-id="rd_2"] img');
  check('inline embed is wrapped by its marker', !!imgMarker);
  check('marker DOM text visible/selectable', q.root.querySelector('[data-rd-id="rd_1"]')?.textContent === 'Alpha ');
  check('no hidden copy: single editor delta has the text once',
    q.getContents().ops.filter((o) => typeof o.insert === 'string' && o.insert.includes('Alpha')).length === 1);

  // --- half-open boundary mapping through external API Delta -----------
  q.setContents([{ insert: 'abcdefghij' }, { insert: '\n' }]);
  q.history.clear();
  const i1 = rd.stageRange(1, 2); // [1,3) BC
  const i2 = rd.stageRange(6, 2); // [6,8) GH
  q.updateContents(new Quill.import('delta')().retain(0).insert('XX'), Quill.sources.API);
  check('insert before shifts both',
    JSON.stringify(rd.getItem(i1.id).segments) === JSON.stringify([{ start: 3, end: 5 }]) &&
    JSON.stringify(rd.getItem(i2.id).segments) === JSON.stringify([{ start: 8, end: 10 }]),
    JSON.stringify(rd.getItems()));
  q.updateContents(new Quill.import('delta')().retain(3).insert('Q'), Quill.sources.API);
  check('insert at left boundary attributed outside',
    JSON.stringify(rd.getItem(i1.id).segments) === JSON.stringify([{ start: 4, end: 6 }]),
    JSON.stringify(rd.getItem(i1.id).segments));
  q.updateContents(new Quill.import('delta')().retain(6).insert('R'), Quill.sources.API);
  check('insert at right boundary attributed outside',
    JSON.stringify(rd.getItem(i1.id).segments) === JSON.stringify([{ start: 4, end: 6 }]) &&
    JSON.stringify(rd.getItem(i2.id).segments) === JSON.stringify([{ start: 10, end: 12 }]),
    JSON.stringify(rd.getItems()));
  q.updateContents(new Quill.import('delta')().retain(4).retain(2, { bold: true }), Quill.sources.API);
  const boldOp = q.getContents().ops.find((o) => o.attributes?.bold === true);
  check('external format keeps marker alongside bold', boldOp?.attributes?.['review-delete'] === i1.id);

  // --- non-adjacent ranges stay distinct after gap deletion ------------
  q.setContents([{ insert: 'ABCDEFGH' }, { insert: '\n' }]);
  q.history.clear();
  const a = rd.stageRange(0, 2); // AB
  const b = rd.stageRange(5, 2); // FG
  q.updateContents(new Quill.import('delta')().retain(2).delete(3), Quill.sources.API);
  const items = rd.getItems();
  check('two items survive gap deletion', items.length === 2 && items.map((i) => i.id).join(',') === `${a.id},${b.id}`,
    items.map((i) => `${i.id}:${JSON.stringify(i.segments)}`).join(' | '));
  check('ranges become adjacent with correct coords',
    JSON.stringify(rd.getItem(a.id).segments) === JSON.stringify([{ start: 0, end: 2 }]) &&
    JSON.stringify(rd.getItem(b.id).segments) === JSON.stringify([{ start: 2, end: 4 }]));
  const domIds = Array.from(q.root.querySelectorAll('.ql-review-delete[data-rd-id]'))
    .map((n) => n.getAttribute('data-rd-id'));
  check('adjacent markers keep separate DOM ids', new Set(domIds).size === 2, domIds.join(','));
  rd.accept(a.id);
  check('accept one leaves the adjacent item', q.getText() === 'FGH\n' && rd.getItems().length === 1 && rd.getItem(b.id)?.segments[0].start === 0,
    q.getText());
  q.history.undo();
  check('undo accept restores both markers',
    rd.getItems().length === 2 &&
    q.root.querySelector(`[data-rd-id="${a.id}"]`)?.textContent === 'AB' &&
    q.root.querySelector(`[data-rd-id="${b.id}"]`)?.textContent === 'FG',
    rd.getItems().map((i) => i.id).join(','));

  // --- reject + undo restores marker and selection ---------------------
  q.setContents([{ insert: 'Hello world' }, { insert: '\n' }]);
  q.history.clear();
  q.setSelection(6, 5, Quill.sources.USER);
  const r = rd.stageRange(6, 5);
  rd.reject(r.id);
  check('reject strips marker attr',
    !q.getContents().ops.some((o) => o.attributes?.['review-delete']),
    JSON.stringify(q.getContents().ops));
  check('reject keeps text', q.getText() === 'Hello world\n');
  q.history.undo();
  check('undo reject restores marker id', rd.getItem(r.id) != null &&
    q.root.querySelector(`[data-rd-id="${r.id}"]`)?.textContent === 'world');
  check('undo reject restores cursor range',
    q.getSelection()?.index === 6 && q.getSelection()?.length === 5,
    JSON.stringify(q.getSelection()));

  // --- accept + undo restores deleted text with marker + selection ------
  q.setContents([{ insert: 'Hello world' }, { insert: '\n' }]);
  q.history.clear();
  q.setSelection(0, 5, Quill.sources.USER);
  const ac = rd.stageRange(0, 5);
  rd.accept(ac.id);
  check('accept deletes for real', q.getText() === ' world\n', JSON.stringify(q.getText()));
  q.history.undo();
  check('undo accept restores text+marker+selection',
    q.getText() === 'Hello world\n' &&
    q.root.querySelector(`[data-rd-id="${ac.id}"]`)?.textContent === 'Hello' &&
    q.getSelection()?.index === 0 && q.getSelection()?.length === 5,
    `${q.getText()} sel=${JSON.stringify(q.getSelection())}`);

  // --- paste over selection goes through the module ---------------------
  q.setContents([{ insert: 'Hello world' }, { insert: '\n' }]);
  q.history.clear();
  q.setSelection(0, 5, Quill.sources.USER);
  q.clipboard.onCapturePaste({
    preventDefault() {},
    clipboardData: { getData: (t) => (t === 'text/plain' ? 'Hi' : '') },
  });
  const pasteItem = rd.getItems()[0];
  const pasteRuns = (() => {
    const runs = new Map();
    let pos = 0;
    for (const op of q.getContents().ops) {
      const len = typeof op.insert === 'string' ? op.insert.length : 1;
      const id = op.attributes?.['review-delete'];
      if (typeof id === 'string') {
        const list = runs.get(id) ?? [];
        const last = list[list.length - 1];
        if (last && last.end === pos) last.end = pos + len;
        else list.push({ start: pos, end: pos + len });
        runs.set(id, list);
      }
      pos += len;
    }
    return runs.get(pasteItem?.id);
  })();
  check('paste replacement staged as one coherent range',
    rd.getItems().length === 1 &&
    JSON.stringify(pasteItem.segments) === JSON.stringify(pasteRuns) &&
    q.root.querySelector(`[data-rd-id="${pasteItem.id}"]`)?.textContent === 'Hello',
    JSON.stringify(rd.getItems()));
  check('pasted text inserted as normal unmarked content',
    q.getText().includes('Hi') &&
    !q.getContents().ops.some((o) => typeof o.insert === 'string' && o.insert.includes('Hi') && o.attributes?.['review-delete']),
    q.getText());

  // --- composition start over a selection stages atomically ------------
  q.setContents([{ insert: 'abcdef' }, { insert: '\n' }]);
  q.history.clear();
  q.focus();
  q.setSelection(2, 2, Quill.sources.USER);
  q.root.dispatchEvent(new CompositionEvent('compositionstart', { bubbles: true, cancelable: true }));
  await sleep(30);
  check('composition-start replacement staged atomically',
    rd.getItems().length === 1 &&
    JSON.stringify(rd.getItems()[0].segments) === JSON.stringify([{ start: 2, end: 4 }]) &&
    q.root.querySelector('.ql-review-delete')?.textContent === 'cd',
    JSON.stringify(rd.getItems()));
  q.root.dispatchEvent(new CompositionEvent('compositionend', { bubbles: true }));
  await sleep(30);

  // --- export rules -----------------------------------------------------
  check('clean export has no review attrs',
    !rd.exportCleanDelta().ops.some((o) => o.attributes?.['review-delete']));
  const exp = rd.exportReview();
  check('review export sidecar shape', exp.kind === 'quill-review-delete' && exp.boundaryRule.includes('[start,end)') && Array.isArray(exp.ranges));

  return out;
});

for (const r of apiReport) check(r.name, r.ok, r.detail);

/* ---------------- Phase 2: trusted real keyboard events --------------- */

async function state() {
  return page.evaluate(() => {
    const { quillA: q, rdA: rd } = window.RDDemo;
    return {
      text: q.getText(),
      items: rd.getItems().map((i) => ({ id: i.id, segments: i.segments })),
      markers: Array.from(q.root.querySelectorAll('.ql-review-delete')).map((n) => ({
        id: n.getAttribute('data-rd-id'),
        text: n.textContent,
      })),
      selection: q.getSelection() ? { index: q.getSelection().index, length: q.getSelection().length } : null,
      activeElement: document.activeElement === q.root || q.root.contains(document.activeElement),
    };
  });
}

// 2a: collapsed caret mid-line, real Backspace (the critical path).
await page.evaluate(() => {
  const { quillA: q, Quill } = window.RDDemo;
  q.setContents([{ insert: 'abcdef' }, { insert: '\n' }]);
  q.history.clear();
  q.focus();
  q.setSelection(3, 0, Quill.sources.USER);
});
await page.waitForTimeout(100);
await page.keyboard.press('Backspace');
await page.waitForTimeout(150);
let s = await state();
check('REAL Backspace mid-line stages [2,3) instead of deleting',
  s.text === 'abcdef\n' &&
  s.items.length === 1 &&
  JSON.stringify(s.items[0].segments) === JSON.stringify([{ start: 2, end: 3 }]) &&
  s.markers.some((m) => m.text === 'c'),
  JSON.stringify(s));

// Real undo shortcut restores marker + cursor.
await page.keyboard.press('Meta+z');
await page.waitForTimeout(150);
s = await state();
check('REAL Cmd+Z undoes staging (marker removed, text intact, caret at 3)',
  s.text === 'abcdef\n' && s.items.length === 0 && s.selection?.index === 3,
  JSON.stringify(s));

// 2b: real selection + Backspace.
await page.evaluate(() => {
  const { quillA: q } = window.RDDemo;
  q.setContents([{ insert: 'Hello world' }, { insert: '\n' }]);
  q.history.clear();
  q.focus();
  q.setSelection(0, 5, window.RDDemo.Quill.sources.USER);
});
await page.waitForTimeout(100);
await page.keyboard.press('Backspace');
await page.waitForTimeout(150);
s = await state();
check('REAL selection Backspace stages [0,5) "Hello"',
  s.text === 'Hello world\n' &&
  s.items.length === 1 &&
  JSON.stringify(s.items[0].segments) === JSON.stringify([{ start: 0, end: 5 }]) &&
  s.markers.some((m) => m.text === 'Hello'),
  JSON.stringify(s));

// Click the Accept button in the demo panel (real mouse) and verify.
await page.click('#review-list .review-item .btn-primary');
await page.waitForTimeout(150);
s = await state();
check('real click on 接受 performs the deletion',
  s.text === ' world\n' && s.items.length === 0,
  JSON.stringify(s));

// The scripted interleave button should run without page errors.
await page.click('#scripted-interleave');
await page.waitForTimeout(3200);
s = await state();
check('scripted interleaving leaves two distinct items',
  s.items.length === 2 && new Set(s.markers.map((m) => m.id)).size === 2,
  JSON.stringify(s.items));

check('no console/page errors during the whole run', consoleErrors.length === 0, consoleErrors.slice(0, 5).join(' || '));

await browser.close();

const failed = results.filter((r) => !r.ok);
console.log(`\n${results.length - failed.length}/${results.length} checks passed`);
process.exit(failed.length === 0 ? 0 : 1);
