import Delta from 'quill-delta';
import { describe, expect, test, vitest } from 'vitest';
import Quill from '../../../src/quill.js';
import { Range } from '../../../src/core/selection.js';
import {
  buildDeleteDelta,
  extractDeleteSpans,
  mapSegmentsThroughDelta,
  scanMarkerRuns,
  stripReviewMarkers,
  REVIEW_DELETE_FORMAT,
} from '../../../src/modules/review-delete.js';
import type {
  ReviewDeleteModule,
  ReviewItem,
} from '../../../src/modules/review-delete.js';

// 1x1 transparent PNG (data URL, no network access needed).
const PNG =
  'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==';

// jsdom does not implement Range#getBoundingClientRect; the real browser
// runner (vitest browser / Playwright) provides it. Quill's focus/scroll
// helpers call it, so stub it for the jsdom verification config. Resolve
// the DOM Range constructor via a live range because this module imports
// Quill's own `Range` model class under the same name.
{
  const domRangePrototype = Object.getPrototypeOf(document.createRange());
  if (typeof domRangePrototype.getBoundingClientRect !== 'function') {
    domRangePrototype.getBoundingClientRect = () =>
      ({
        top: 0,
        left: 0,
        right: 0,
        bottom: 0,
        width: 0,
        height: 0,
        x: 0,
        y: 0,
        toJSON: () => ({}),
      }) as DOMRect;
  }
}

interface EditorHarness {
  container: HTMLDivElement;
  quill: Quill;
  rd: ReviewDeleteModule;
}

function createEditor(
  contents?: Delta | Array<Record<string, unknown>>,
  options: { enabled?: boolean; installReview?: boolean } = {},
): EditorHarness {
  const installReview = options.installReview ?? true;
  const container = document.body.appendChild(document.createElement('div'));
  const modules: Record<string, unknown> = {
    history: { delay: 0, maxStack: 200 },
  };
  if (installReview) {
    modules['review-delete'] = { enabled: options.enabled ?? true };
  }
  const quill = new Quill(container, { modules });
  if (contents) {
    quill.setContents(contents as Delta, Quill.sources.API);
  }
  quill.history.clear();
  const rd = installReview
    ? (quill.getModule('review-delete') as ReviewDeleteModule)
    : (undefined as unknown as ReviewDeleteModule);
  return { container, quill, rd };
}

function dispatchKey(
  target: HTMLElement,
  key: string,
  init: Partial<KeyboardEventInit> = {},
): KeyboardEvent {
  const event = new KeyboardEvent('keydown', {
    key,
    bubbles: true,
    cancelable: true,
    ...init,
  });
  target.dispatchEvent(event);
  return event;
}

const markerIds = (quill: Quill): string[] =>
  Array.from(
    quill.root.querySelectorAll<HTMLElement>(`.ql-review-delete[data-rd-id]`),
  )
    .map((node) => node.getAttribute('data-rd-id') as string)
    .filter((id, index, all) => all.indexOf(id) === index);

const markerText = (quill: Quill, id: string): string => {
  const node = quill.root.querySelector<HTMLElement>(
    `.ql-review-delete[data-rd-id="${id}"]`,
  );
  return node?.textContent ?? '';
};

describe('ReviewDelete — pure Delta mapping rules', () => {
  test('insertion at the inclusive left boundary is attributed outside', () => {
    // Segment [2,5) owns old units 2,3,4. Insert "AB" at gap 2.
    const change = new Delta().retain(2).insert('AB');
    const mapped = mapSegmentsThroughDelta([{ start: 2, end: 5 }], change, 10);
    expect(mapped).toEqual([{ start: 4, end: 7 }]);
  });

  test('insertion at the exclusive right boundary is attributed outside', () => {
    // Segment [0,5); insert "AB" at gap 5 (the end boundary).
    const change = new Delta().retain(5).insert('AB');
    const mapped = mapSegmentsThroughDelta([{ start: 0, end: 5 }], change, 10);
    expect(mapped).toEqual([{ start: 0, end: 5 }]);
  });

  test('insertion inside a segment splits it around the new content', () => {
    const change = new Delta().retain(3).insert('X');
    const mapped = mapSegmentsThroughDelta([{ start: 0, end: 5 }], change, 10);
    expect(mapped).toEqual([
      { start: 0, end: 3 },
      { start: 4, end: 6 },
    ]);
  });

  test('deletion overlapping a segment clips it and merges survivors', () => {
    // Delete old units [2,4) which cut through [0,5).
    const change = new Delta().retain(2).delete(2);
    const mapped = mapSegmentsThroughDelta([{ start: 0, end: 5 }], change, 10);
    expect(mapped).toEqual([{ start: 0, end: 3 }]);
  });

  test('deletion of the whole segment maps to empty', () => {
    const change = new Delta().retain(2).delete(3);
    const mapped = mapSegmentsThroughDelta([{ start: 2, end: 5 }], change, 10);
    expect(mapped).toEqual([]);
  });

  test('extractDeleteSpans reads coordinates in the pre-change document', () => {
    const delta = new Delta()
      .retain(2)
      .delete(3)
      .concat(new Delta().insert('pasted'));
    expect(extractDeleteSpans(delta)).toEqual([{ start: 2, end: 5 }]);
  });

  test('scanMarkerRuns groups text and embed units by id', () => {
    const delta = new Delta()
      .insert('ab', { [REVIEW_DELETE_FORMAT]: 'rd_1' })
      .insert({ image: PNG }, { [REVIEW_DELETE_FORMAT]: 'rd_1' })
      .insert('cd', { [REVIEW_DELETE_FORMAT]: 'rd_2' })
      .insert('\n');
    const runs = scanMarkerRuns(delta);
    expect(runs.get('rd_1')).toEqual([{ start: 0, end: 3 }]);
    expect(runs.get('rd_2')).toEqual([{ start: 3, end: 5 }]);
  });

  test('stripReviewMarkers removes only review attributes', () => {
    const delta = new Delta().insert('x', {
      [REVIEW_DELETE_FORMAT]: 'rd_1',
      bold: true,
    });
    const clean = stripReviewMarkers(delta);
    expect(clean.ops).toEqual([{ insert: 'x', attributes: { bold: true } }]);
  });

  test('buildDeleteDelta lays out disjoint ranges in original coordinates', () => {
    const delta = buildDeleteDelta([
      { start: 8, end: 10 },
      { start: 1, end: 3 },
    ]);
    expect(delta.ops).toEqual([
      { retain: 1 },
      { delete: 2 },
      { retain: 5 },
      { delete: 2 },
    ]);
  });
});

describe('ReviewDelete — staging on the real document', () => {
  test('marks text and inline embeds without removing or copying content', () => {
    const { quill, rd, container } = createEditor([
      { insert: 'Alpha ' },
      { insert: { image: PNG } },
      { insert: 'Beta' },
      { insert: '\n' },
    ]);

    const textItem = rd.stageRange(0, 6); // "Alpha "
    expect(textItem.id).toBe('rd_1');
    expect(textItem.segments).toEqual([{ start: 0, end: 6 }]);

    // The real content is still all there.
    expect(quill.getText()).toBe('Alpha Beta\n');

    // Marker is a Delta attribute on the real text op.
    const alphaOp = quill
      .getContents()
      .ops.find(
        (op) => typeof op.insert === 'string' && op.insert.includes('Alpha'),
      );
    expect(alphaOp?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_1');

    // Marker renders as a real span around the original text.
    const textMarker = container.querySelector<HTMLElement>(
      '[data-rd-id="rd_1"]',
    );
    expect(textMarker).not.toBeNull();
    expect(textMarker?.textContent).toBe('Alpha ');
    expect(textMarker?.classList.contains('ql-review-delete')).toBe(true);

    // Mark the inline image embed (index 6, one Delta unit).
    const imageItem = rd.stageRange(6, 1);
    expect(imageItem.id).toBe('rd_2');
    const imageMarker = container.querySelector<HTMLElement>(
      '[data-rd-id="rd_2"]',
    );
    expect(imageMarker?.querySelector('img')).not.toBeNull();
    const imageOp = quill
      .getContents()
      .ops.find((op) => typeof op.insert === 'object' && 'image' in op.insert);
    expect(imageOp?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_2');

    // Two disjoint items keep distinct identities.
    expect(rd.getItems().map((item) => item.id)).toEqual(['rd_1', 'rd_2']);
    expect(markerIds(quill).sort()).toEqual(['rd_1', 'rd_2']);

    // Exports.
    const review = rd.exportReview();
    expect(review.kind).toBe('quill-review-delete');
    expect(review.boundaryRule).toBe('half-open [start,end)');
    expect(review.ranges).toHaveLength(2);
    expect(
      rd
        .exportCleanDelta()
        .ops.some((op) => op.attributes?.[REVIEW_DELETE_FORMAT]),
    ).toBe(false);
    expect(rd.exportDelta()).toEqual(quill.getContents());
  });

  test('keyboard Backspace stages the deleted character and undo restores marker+cursor', () => {
    const { quill, rd } = createEditor([
      { insert: 'abcdef' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(3, 0, Quill.sources.USER);

    const event = dispatchKey(quill.root, 'Backspace');
    expect(event.defaultPrevented).toBe(true);

    // Nothing was actually removed; the character "c" is now pending.
    expect(quill.getText()).toBe('abcdef\n');
    expect(rd.getItems()).toHaveLength(1);
    const item = rd.getItems()[0] as ReviewItem;
    expect(item.segments).toEqual([{ start: 2, end: 3 }]);
    expect(markerText(quill, item.id)).toBe('c');

    // Undo the staging: marker disappears, cursor returns to index 3.
    quill.history.undo();
    expect(rd.getItems()).toEqual([]);
    expect(markerIds(quill)).toEqual([]);
    expect(quill.getText()).toBe('abcdef\n');
    expect(quill.getSelection()).toEqual(new Range(3, 0));

    // Redo restores the marker and its id together with the cursor.
    quill.history.redo();
    expect(rd.getItems().map((i) => i.id)).toEqual(['rd_1']);
    expect(markerText(quill, 'rd_1')).toBe('c');
    expect(quill.getSelection()?.index).toBe(3);
  });

  test('non-collapsed Delete/Backspace over a selection stages the whole range', () => {
    const { quill, rd } = createEditor([
      { insert: 'Hello world' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(0, 5, Quill.sources.USER); // "Hello"

    dispatchKey(quill.root, 'Backspace');
    expect(quill.getText()).toBe('Hello world\n');
    expect(rd.getItems()[0]?.segments).toEqual([{ start: 0, end: 5 }]);
    expect(markerText(quill, rd.getItems()[0]!.id)).toBe('Hello');
    // The gesture was cancelled by the module (no native deletion).
    expect(quill.root.querySelector('.ql-review-delete')?.textContent).toBe(
      'Hello',
    );
  });

  test('cut goes through the module instead of deleting', () => {
    const { quill, rd } = createEditor([
      { insert: 'cut me now' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(0, 3, Quill.sources.USER); // "cut"
    const setData = vitest.fn();
    quill.clipboard.onCaptureCopy(
      {
        preventDefault: vitest.fn(),
        clipboardData: { setData },
      } as unknown as ClipboardEvent,
      true,
    );
    expect(quill.getText()).toBe('cut me now\n');
    expect(rd.getItems()[0]?.segments).toEqual([{ start: 0, end: 3 }]);
    expect(setData).toHaveBeenCalledWith('text/plain', 'cut');
  });
});

describe('ReviewDelete — accept / reject / undo chain', () => {
  test('accept truly deletes; undo restores text, marker and selection', () => {
    const { quill, rd } = createEditor([
      { insert: 'Hello world' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(0, 5, Quill.sources.USER);
    dispatchKey(quill.root, 'Backspace');
    const id = rd.getItems()[0]!.id;
    expect(id).toBe('rd_1');

    const acceptDelta = rd.accept(id);
    expect(acceptDelta?.ops).toContainEqual({ delete: 5 });
    expect(quill.getText()).toBe(' world\n');
    expect(rd.getItems()).toEqual([]);
    expect(markerIds(quill)).toEqual([]);

    // Undo accept: the deleted text comes back WITH its marker and the
    // original selection is restored.
    quill.history.undo();
    expect(quill.getText()).toBe('Hello world\n');
    expect(rd.getItems().map((i) => i.id)).toEqual(['rd_1']);
    expect(markerText(quill, 'rd_1')).toBe('Hello');
    expect(quill.getSelection()).toEqual(new Range(0, 5));

    // Redo accepts again.
    quill.history.redo();
    expect(quill.getText()).toBe(' world\n');
    expect(rd.getItems()).toEqual([]);
  });

  test('reject removes the marker and is itself undoable', () => {
    const { quill, rd } = createEditor([
      { insert: 'Hello world' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(6, 5, Quill.sources.USER); // "world"
    const item = rd.stageRange(6, 5);
    expect(item.id).toBe('rd_1');

    const rejectDelta = rd.reject('rd_1');
    expect(rejectDelta?.ops.some((op) => op.retain === 5)).toBe(true);
    // Content is back to plain text; the exact op splitting of the
    // trailing newline differs across DOM/Delta round-trip environments.
    expect(quill.getText()).toBe('Hello world\n');
    expect(
      quill
        .getContents()
        .ops.every((op) => op.attributes?.[REVIEW_DELETE_FORMAT] == null),
    ).toBe(true);
    expect(rd.getItems()).toEqual([]);

    // Undo reject restores the marker (same id) and the caret range.
    quill.history.undo();
    expect(rd.getItems().map((i) => i.id)).toEqual(['rd_1']);
    expect(markerText(quill, 'rd_1')).toBe('world');
    expect(quill.getSelection()).toEqual(new Range(6, 5));
  });

  test('acceptAll and rejectAll operate on every item', () => {
    const { quill, rd } = createEditor([
      { insert: 'aaa bbb ccc' },
      { insert: '\n' },
    ]);
    rd.stageRange(0, 3); // aaa
    rd.stageRange(4, 3); // bbb
    expect(rd.getItems()).toHaveLength(2);

    const rejected = rd.rejectAll();
    expect(rejected).toHaveLength(2);
    expect(rd.getItems()).toEqual([]);
    expect(quill.getText()).toBe('aaa bbb ccc\n');

    rd.stageRange(0, 3);
    rd.stageRange(4, 3);
    const accepted = rd.acceptAll();
    expect(accepted).toHaveLength(2);
    // Removing [0,3) "aaa" and [4,7) "bbb" leaves the two separating
    // spaces plus "ccc": "  ccc".
    expect(quill.getText()).toBe('  ccc\n');
    expect(rd.getItems()).toEqual([]);
  });
});

describe('ReviewDelete — external updateContents mapping and interleaving', () => {
  test('boundary inserts follow the half-open rule and formats keep markers', () => {
    const { quill, rd } = createEditor([
      { insert: 'abcdefghij' },
      { insert: '\n' },
    ]);
    rd.stageRange(1, 2); // [1,3) "bc" -> rd_1
    rd.stageRange(6, 2); // [6,8) "gh" -> rd_2

    // External insert at position 0 shifts both ranges.
    quill.updateContents(new Delta().retain(0).insert('XX'), Quill.sources.API);
    expect(rd.getItems().find((i) => i.id === 'rd_1')?.segments).toEqual([
      { start: 3, end: 5 },
    ]);
    expect(rd.getItems().find((i) => i.id === 'rd_2')?.segments).toEqual([
      { start: 8, end: 10 },
    ]);

    // Insert exactly at rd_1's left boundary (now 3): attributed outside.
    quill.updateContents(new Delta().retain(3).insert('Q'), Quill.sources.API);
    expect(rd.getItems().find((i) => i.id === 'rd_1')?.segments).toEqual([
      { start: 4, end: 6 },
    ]);
    expect(rd.getItems().find((i) => i.id === 'rd_2')?.segments).toEqual([
      { start: 9, end: 11 },
    ]);

    // Insert exactly at rd_1's right boundary (now 6): attributed outside.
    quill.updateContents(new Delta().retain(6).insert('R'), Quill.sources.API);
    expect(rd.getItems().find((i) => i.id === 'rd_1')?.segments).toEqual([
      { start: 4, end: 6 },
    ]);
    expect(rd.getItems().find((i) => i.id === 'rd_2')?.segments).toEqual([
      { start: 10, end: 12 },
    ]);

    // External formatting over rd_1 does not move the range and keeps
    // the marker attribute alongside bold.
    quill.updateContents(
      new Delta().retain(4).retain(2, { bold: true }),
      Quill.sources.API,
    );
    const boldOp = quill
      .getContents()
      .ops.find((op) => op.attributes?.bold === true);
    expect(boldOp?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_1');
    expect(rd.getItems().find((i) => i.id === 'rd_1')?.segments).toEqual([
      { start: 4, end: 6 },
    ]);
  });

  test('non-adjacent deletions stay distinct when the gap is removed and ranges become adjacent', () => {
    const { quill, rd } = createEditor([
      { insert: 'ABCDEFGH' },
      { insert: '\n' },
    ]);
    rd.stageRange(0, 2); // [0,2) "AB" rd_1
    rd.stageRange(5, 2); // [5,7) "FG" rd_2

    // External editor deletes the gap "CDE" [2,5).
    quill.updateContents(new Delta().retain(2).delete(3), Quill.sources.API);

    const items = rd.getItems();
    expect(items.map((i) => i.id)).toEqual(['rd_1', 'rd_2']);
    expect(items.find((i) => i.id === 'rd_1')?.segments).toEqual([
      { start: 0, end: 2 },
    ]);
    expect(items.find((i) => i.id === 'rd_2')?.segments).toEqual([
      { start: 2, end: 4 },
    ]);
    // Adjacent marker spans with different ids must not merge in the DOM.
    expect(markerIds(quill).sort()).toEqual(['rd_1', 'rd_2']);
    expect(markerText(quill, 'rd_1')).toBe('AB');
    expect(markerText(quill, 'rd_2')).toBe('FG');
    expect(quill.getText()).toBe('ABFGH\n');

    // Accepting the first must not touch the adjacent second range.
    rd.accept('rd_1');
    expect(quill.getText()).toBe('FGH\n');
    expect(rd.getItems().map((i) => i.id)).toEqual(['rd_2']);
    expect(rd.getItem('rd_2')?.segments).toEqual([{ start: 0, end: 2 }]);
    expect(markerText(quill, 'rd_2')).toBe('FG');

    // Undo the accept restores AB + rd_1 and remaps rd_2 back.
    quill.history.undo();
    expect(
      rd
        .getItems()
        .map((i) => i.id)
        .sort(),
    ).toEqual(['rd_1', 'rd_2']);
    expect(markerText(quill, 'rd_1')).toBe('AB');
    expect(markerText(quill, 'rd_2')).toBe('FG');
  });

  test('two-editor wiring: editor B changes flow through updateContents into A and the undo chain restores markers', () => {
    const initial = [{ insert: 'The quick brown fox' }, { insert: '\n' }];
    const editorA = createEditor(initial);
    // Editor B is a plain Quill (no review module), exactly like the
    // second editor in the standalone example.
    const editorB = createEditor(initial, { installReview: false });
    const { quill: a, rd: rdA } = editorA;
    const { quill: b } = editorB;

    // The demo wiring: every change from editor B is an external
    // updateContents (API source) into the review editor A.
    b.on(Quill.events.TEXT_CHANGE, (change: Delta) => {
      rdA.applyExternalChange(change);
    });

    // A has a pending deletion on "quick" [4,9).
    rdA.stageRange(4, 5);
    expect(rdA.getItem('rd_1')?.segments).toEqual([{ start: 4, end: 9 }]);

    // B inserts a prefix; A's range follows the mapping.
    b.insertText(0, 'X', Quill.sources.USER);
    expect(rdA.getItem('rd_1')?.segments).toEqual([{ start: 5, end: 10 }]);
    expect(a.getText()).toBe(b.getText());
    expect(a.getText()).toBe('XThe quick brown fox\n');

    // B bolds "quick" (now at [5,10) after the prefix).
    b.formatText(5, 5, 'bold', true, Quill.sources.USER);
    const quickOp = a
      .getContents()
      .ops.find((op) => typeof op.insert === 'string' && op.insert === 'quick');
    expect(quickOp?.attributes?.bold).toBe(true);
    expect(quickOp?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_1');

    // B deletes the letter "i" inside "quick"; the external deletion
    // clips the pending range but keeps the same review item.
    b.deleteText(7, 1, Quill.sources.USER);
    expect(a.getText()).toBe(b.getText());
    expect(a.getText()).toBe('XThe quck brown fox\n');
    expect(rdA.getItems()).toHaveLength(1);
    expect(markerText(a, 'rd_1')).toBe('quck');

    // Accept the remaining marked run.
    rdA.accept('rd_1');
    expect(a.getText()).toBe('XThe  brown fox\n');
    expect(rdA.getItems()).toEqual([]);

    // Undo #1: accept inverse restores "quck" with marker + bold.
    a.history.undo();
    expect(rdA.getItem('rd_1')).not.toBeUndefined();
    expect(markerText(a, 'rd_1')).toBe('quck');
    const restored = a
      .getContents()
      .ops.find((op) => typeof op.insert === 'string' && op.insert === 'quck');
    expect(restored?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_1');
    expect(restored?.attributes?.bold).toBe(true);

    // Undo #2: the interleaved external delete of "i" is reversed too,
    // restoring the full "quick" marker run.
    a.history.undo();
    expect(markerText(a, 'rd_1')).toBe('quick');
    expect(a.getText()).toBe('XThe quick brown fox\n');

    // Undo #3: the external bold is reversed; the marker survives.
    a.history.undo();
    const unbolded = a
      .getContents()
      .ops.find((op) => typeof op.insert === 'string' && op.insert === 'quick');
    expect(unbolded?.attributes?.bold).toBeUndefined();
    expect(unbolded?.attributes?.[REVIEW_DELETE_FORMAT]).toBe('rd_1');
  });
});

describe('ReviewDelete — paste and composition cannot bypass', () => {
  test('paste over a selection stages the replaced range and inserts pasted text normally', () => {
    const { quill, rd } = createEditor([
      { insert: 'Hello world' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(0, 5, Quill.sources.USER); // "Hello"

    quill.clipboard.onCapturePaste({
      preventDefault: vitest.fn(),
      clipboardData: {
        getData: (type: string) => (type === 'text/plain' ? 'Hi' : ''),
      },
    } as unknown as ClipboardEvent);

    // The replaced selection becomes exactly one coherent pending item;
    // its stored coordinates must agree with the marker runs in the real
    // Delta (the paste insertion may sit before or after the marked run
    // depending on Quill's mixed-delta application order).
    expect(rd.getItems()).toHaveLength(1);
    const id = rd.getItems()[0]!.id;
    const scanned = scanMarkerRuns(quill.getContents()).get(id);
    expect(rd.getItems()[0]!.segments).toEqual(scanned);
    expect(markerText(quill, id)).toBe('Hello');
    // ...and the pasted text is real, unmarked content.
    expect(quill.getText()).toContain('Hi');
    const hiOp = quill
      .getContents()
      .ops.find(
        (op) => typeof op.insert === 'string' && op.insert.includes('Hi'),
      );
    expect(hiOp?.attributes?.[REVIEW_DELETE_FORMAT]).toBeUndefined();

    // One undo reverts the whole paste replacement (marker + inserted text).
    quill.history.undo();
    expect(quill.getText()).toBe('Hello world\n');
    expect(rd.getItems()).toEqual([]);
  });

  test('composition start over a selection stages the selection atomically', async () => {
    const { quill, rd } = createEditor([
      { insert: 'abcdef' },
      { insert: '\n' },
    ]);
    quill.focus();
    quill.setSelection(2, 2, Quill.sources.USER); // "cd"

    const startEvent = new CompositionEvent('compositionstart', {
      bubbles: true,
      cancelable: true,
    });
    quill.root.dispatchEvent(startEvent);

    expect(rd.getItems()).toHaveLength(1);
    expect(rd.getItems()[0]!.segments).toEqual([{ start: 2, end: 4 }]);
    expect(markerText(quill, rd.getItems()[0]!.id)).toBe('cd');
    expect(quill.getText()).toBe('abcdef\n');

    // An insertion at the right boundary during composition maps the
    // half-open range without absorbing the new text.
    quill.insertText(4, 'x', Quill.sources.USER);
    expect(rd.getItems()[0]!.segments).toEqual([{ start: 2, end: 4 }]);
    expect(markerText(quill, rd.getItems()[0]!.id)).toBe('cd');

    quill.root.dispatchEvent(
      new CompositionEvent('compositionend', { bubbles: true }),
    );
    await new Promise((resolve) => setTimeout(resolve, 20));
    expect(quill.composition.isComposing).toBe(false);
    // No half / duplicate ranges.
    expect(rd.getItems()).toHaveLength(1);
    expect(markerIds(quill)).toEqual([rd.getItems()[0]!.id]);
  });

  test('disabling the module passes USER deletes through natively; re-enabling stages again', () => {
    const { quill, rd } = createEditor([
      { insert: 'abcdef' },
      { insert: '\n' },
    ]);
    rd.disable();
    quill.focus();
    quill.setSelection(2, 0, Quill.sources.USER);
    // The patched deleteText gate must not intercept while disabled.
    quill.deleteText(1, 1, Quill.sources.USER); // removes "b"
    expect(quill.getText()).toBe('acdef\n');
    expect(rd.getItems()).toEqual([]);

    rd.enable();
    quill.setSelection(2, 0, Quill.sources.USER); // caret before index 2 ("d")
    dispatchKey(quill.root, 'Backspace');
    // Capture preemption stages the preceding unit ("c" at [1,2)).
    expect(rd.getItems()).toHaveLength(1);
    expect(rd.getItems()[0]!.segments).toEqual([{ start: 1, end: 2 }]);
    expect(quill.getText()).toBe('acdef\n');
  });

  test('destroy detaches the interception and restores prototype methods', () => {
    const { quill, rd } = createEditor([{ insert: 'abc' }, { insert: '\n' }]);
    rd.destroy();
    expect(Object.prototype.hasOwnProperty.call(quill, 'updateContents')).toBe(
      false,
    );
    expect(Object.prototype.hasOwnProperty.call(quill, 'deleteText')).toBe(
      false,
    );
    // After destroy, USER delete behaves natively.
    quill.deleteText(0, 1, Quill.sources.USER);
    expect(quill.getText()).toBe('bc\n');
  });
});
