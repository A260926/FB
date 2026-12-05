import assert from 'node:assert/strict';
import { describe, it } from 'node:test';

import IMask, { InputMask } from '../../src';
import MaskElementStub from './mask-element-stub';
import type { InputHistoryReconfigureState } from '../../src/controls/input-history';


type TestStub = MaskElementStub & {
  _unsafeSelectionStart: number;
  _unsafeSelectionEnd: number;
};

type AnyInput = InputMask<Record<string, any>>;


const SIMPLE_OPTS = {
  mask: 'left/right',
  blocks: {
    left: { mask: '00' },
    right: { mask: '000' },
  },
  lazy: false,
};

const REORDERED_OPTS = {
  mask: 'right::left',
  blocks: {
    right: { mask: '000' },
    left: { mask: '00' },
  },
  lazy: false,
};

const NUMBER_COMMA_OPTS = {
  mask: 'amount',
  blocks: {
    amount: { mask: Number, radix: ',', scale: 2, thousandsSeparator: '.' },
  },
  lazy: false,
};

const NUMBER_DOT_OPTS = {
  mask: 'amount',
  blocks: {
    amount: { mask: Number, radix: '.', scale: 2, thousandsSeparator: ',' },
  },
  lazy: false,
};


function createInput (opts: Record<string, any>): { el: TestStub, input: AnyInput } {
  const el = new MaskElementStub() as TestStub;
  const input = new InputMask(el, opts as any) as AnyInput;
  return { el, input };
}

/** Emulates a browser `input` event carrying one typed character. */
function typeChar (input: AnyInput, el: TestStub, ch: string): void {
  const selection = input._selection ?? { start: el.selectionStart, end: el.selectionEnd };
  const oldDisplay = input.displayValue;
  el.value = oldDisplay.slice(0, selection.start) + ch + oldDisplay.slice(selection.end);
  const cursor = selection.start + ch.length;
  el.select(cursor, cursor);
  (input as any)._onInput({});
}

/** Emulates a browser backspace `input` event. */
function pressBackspace (input: AnyInput, el: TestStub): void {
  const selection = input._selection ?? { start: el.selectionStart, end: el.selectionEnd };
  let start = selection.start;
  const end = selection.end;
  if (start === end) start = Math.max(0, start - 1);
  el.value = input.displayValue.slice(0, start) + input.displayValue.slice(end);
  el.select(start, start);
  (input as any)._onInput({});
}

function selectRange (input: AnyInput, el: TestStub, start: number, end: number = start): void {
  el.select(start, end);
  input._saveSelection();
}

function reconfigureEntry (input: AnyInput): InputHistoryReconfigureState | undefined {
  return input.history.states.find((s: any) => s.reconfigure) as InputHistoryReconfigureState | undefined;
}


describe('InputMask.reconfigureBlocks', function () {
  it('migrates named blocks by name when layout is reordered (left/right -> right::left)', function () {
    const { el, input } = createInput(SIMPLE_OPTS);

    for (const ch of '12345') typeChar(input, el, ch);
    assert.equal(el.value, '12/345');
    assert.equal(input.masked.maskedBlock('left').typedValue, '12');
    assert.equal(input.masked.maskedBlock('right').typedValue, '345');

    selectRange(input, el, 1, 5);

    const seenAtAccept: Array<{ mask: string, value: string, left: string, right: string }> = [];
    let acceptCount = 0;
    let completeCount = 0;
    input.on('accept', () => {
      ++acceptCount;
      seenAtAccept.push({
        mask: input.masked.mask as string,
        value: el.value,
        left: input.masked.maskedBlock('left')?.typedValue as string,
        right: input.masked.maskedBlock('right')?.typedValue as string,
      });
    });
    input.on('complete', () => ++completeCount);

    const result = input.reconfigureBlocks(REORDERED_OPTS as any);

    assert.equal(result, true);
    // the whole value must NOT be re-segmented: each named block keeps its own value
    assert.equal(el.value, '345::12');
    assert.equal(input.value, '345::12');
    assert.equal(input.unmaskedValue, '34512');
    assert.equal(input.masked.mask, 'right::left');
    assert.equal(input.masked.maskedBlock('right').typedValue, '345');
    assert.equal(input.masked.maskedBlock('left').typedValue, '12');
    assert.deepEqual(seenAtAccept, [{ mask: 'right::left', value: '345::12', left: '12', right: '345' }]);
    assert.equal(acceptCount, 1, 'exactly one accept event');
    assert.equal(completeCount, 1, 'exactly one complete event');

    // cross-block selection is anchored by block name + intra-block input count,
    // endpoints are independently mapped and the reversed order is swapped
    assert.equal(el.selectionStart, 2);
    assert.equal(el.selectionEnd, 6);

    input.destroy();
  });

  it('preserves the numeric value when a Number block changes decimal separator', function () {
    const { el, input } = createInput(NUMBER_COMMA_OPTS);

    input.typedValue = 1234.5;
    assert.equal(el.value, '1.234,5');
    assert.equal(input.masked.maskedBlock('amount').typedValue, 1234.5);
    assert.equal(input.masked.maskedBlock('amount').rawInputValue, '1234,5');

    let completeCount = 0;
    input.on('complete', () => ++completeCount);

    const result = input.reconfigureBlocks(NUMBER_DOT_OPTS as any);

    assert.equal(result, true);
    // format characters (radix / thousands separators) are not user data
    assert.equal(el.value, '1,234.5');
    const amount = input.masked.maskedBlock('amount');
    assert.strictEqual(amount.typedValue, 1234.5);
    assert.equal(amount.unmaskedValue, '1234.5');
    assert.equal(amount.rawInputValue, '1234.5');
    assert.equal(completeCount, 1);

    input.destroy();
  });

  it('migrates incomplete blocks by verbatim block rawInputValue', function () {
    const { el, input } = createInput(SIMPLE_OPTS);

    input.unmaskedValue = '1';
    const leftBefore = input.masked.maskedBlock('left');
    assert.equal(leftBefore.rawInputValue, '1');
    assert.equal(leftBefore.isComplete, false);
    assert.equal(input.masked.maskedBlock('right').rawInputValue, '');

    const result = input.reconfigureBlocks(REORDERED_OPTS as any);
    assert.equal(result, true);

    const leftAfter = input.masked.maskedBlock('left');
    const rightAfter = input.masked.maskedBlock('right');
    assert.equal(leftAfter.rawInputValue, '1', 'partial raw input is preserved verbatim');
    assert.equal(leftAfter.isComplete, false);
    assert.ok(leftAfter.displayValue.indexOf('1') === 0);
    assert.equal(rightAfter.rawInputValue, '');
    assert.equal(rightAfter.unmaskedValue, '');
    assert.equal(el.value, '___::1_');

    input.destroy();

    // widening a retained block still receives the partial value losslessly
    const widened = createInput(SIMPLE_OPTS);
    widened.input.unmaskedValue = '1';
    const ok = widened.input.reconfigureBlocks({
      mask: 'left/right',
      blocks: { left: { mask: '000' }, right: { mask: '000' } },
      lazy: false,
    } as any);
    assert.equal(ok, true);
    const wideLeft = widened.input.masked.maskedBlock('left');
    assert.equal(wideLeft.rawInputValue, '1');
    assert.equal(wideLeft.unmaskedValue, '1');
    assert.equal(wideLeft.isComplete, false);
    widened.input.destroy();
  });

  it('starts new blocks empty and drops removed blocks with no hidden copy', function () {
    const abcOpts = {
      mask: 'a/b/c',
      blocks: { a: { mask: '00' }, b: { mask: '00' }, c: { mask: '00' } },
      lazy: false,
    };
    const acOpts = {
      mask: 'a/c',
      blocks: { a: { mask: '00' }, c: { mask: '00' } },
      lazy: false,
    };

    const { el, input } = createInput(abcOpts);
    input.unmaskedValue = '112233';
    assert.equal(el.value, '11/22/33');

    assert.equal(input.reconfigureBlocks(acOpts as any), true);
    assert.equal(el.value, '11/33');
    assert.equal(input.masked._maskedBlocks.b, undefined);
    assert.equal(input.masked.maskedBlocks('b').length, 0);
    assert.equal(input.masked.maskedBlock('a').typedValue, '11');
    assert.equal(input.masked.maskedBlock('c').typedValue, '33');

    // switching back recreates b from empty: no hidden old value resurrects
    assert.equal(input.reconfigureBlocks(abcOpts as any), true);
    assert.equal(el.value, '11/__/33');
    const b = input.masked.maskedBlock('b');
    assert.ok(b, 'b block exists again');
    assert.equal(b.unmaskedValue, '');
    assert.equal(b.rawInputValue, '');
    assert.equal(b.typedValue, '');
    assert.equal(input.masked.maskedBlock('a').typedValue, '11');
    assert.equal(input.masked.maskedBlock('c').typedValue, '33');

    // a brand new block added by the switch is empty as well
    assert.equal(input.reconfigureBlocks({
      mask: 'a/c/d',
      blocks: { a: { mask: '00' }, c: { mask: '00' }, d: { mask: '0' } },
      lazy: false,
    } as any), true);
    const d = input.masked.maskedBlock('d');
    assert.ok(d);
    assert.equal(d.unmaskedValue, '');
    assert.equal(d.rawInputValue, '');
    assert.equal(d.displayValue, '_');

    input.destroy();
  });

  it('maps selection when the endpoint block disappears', function () {
    const abcOpts = {
      mask: 'a/b/c',
      blocks: { a: { mask: '00' }, b: { mask: '00' }, c: { mask: '00' } },
      lazy: false,
    };

    // endpoint anchored to vanished b -> first retained block to its right (c) start
    {
      const { el, input } = createInput(abcOpts);
      input.unmaskedValue = '112233';
      assert.equal(el.value, '11/22/33');
      selectRange(input, el, 5, 6); // b tail / separator boundary prefers left block b
      assert.equal(input.reconfigureBlocks({
        mask: 'a/c',
        blocks: { a: { mask: '00' }, c: { mask: '00' } },
        lazy: false,
      } as any), true);
      assert.equal(el.value, '11/33');
      assert.equal(el.selectionStart, 3); // c block head in '11/33'
      assert.equal(el.selectionEnd, 3);
      input.destroy();
    }

    // vanished c with no retained block to the right -> end of new text
    {
      const { el, input } = createInput(abcOpts);
      input.unmaskedValue = '112233';
      selectRange(input, el, 7, 8); // inside c / c tail
      assert.equal(input.reconfigureBlocks({
        mask: 'a/b',
        blocks: { a: { mask: '00' }, b: { mask: '00' } },
        lazy: false,
      } as any), true);
      assert.equal(el.value, '11/22');
      assert.equal(el.selectionStart, el.value.length);
      assert.equal(el.selectionEnd, el.value.length);
      input.destroy();
    }
  });

  it('returns false and keeps options, model, text, selection, history and events untouched', function () {
    const { el, input } = createInput(SIMPLE_OPTS);
    input.unmaskedValue = '12345';
    selectRange(input, el, 1, 5);

    const snapshot = {
      value: el.value,
      start: el.selectionStart,
      end: el.selectionEnd,
      mask: input.masked.mask,
      masked: input.masked,
      historyLength: input.history.states.length,
      historyIndex: input.history.currentIndex,
      left: input.masked.maskedBlock('left').typedValue,
      right: input.masked.maskedBlock('right').typedValue,
    };

    let events = 0;
    input.on('accept', () => ++events);
    input.on('complete', () => ++events);

    const invalidCalls: Array<[string, any]> = [
      ['non-pattern model', { mask: Number }],
      ['duplicate block name referenced twice', { mask: 'x/x', blocks: { x: { mask: '00' } } }],
      ['unnamed editable slot', { mask: '00/left', blocks: { left: { mask: '00' } } }],
      ['retained block narrower than its complete value', {
        mask: 'left/right',
        blocks: { left: { mask: '0' }, right: { mask: '000' } },
      }],
      ['custom validate hook', { mask: 'left', blocks: { left: { mask: '00', validate: () => true } } }],
      ['custom prepare hook at top level', { mask: 'left', blocks: { left: { mask: '00' } }, prepare: () => '' }],
      ['non-object options', null],
      ['string options', 'right::left'],
    ];

    for (const [label, opts] of invalidCalls) {
      const result = input.reconfigureBlocks(opts);
      assert.equal(result, false, `expected false for ${label}`);
    }

    assert.equal(events, 0, 'no accept/complete events from failed switches');
    assert.equal(el.value, snapshot.value);
    assert.equal(el.selectionStart, snapshot.start);
    assert.equal(el.selectionEnd, snapshot.end);
    assert.equal(input.masked, snapshot.masked, 'model instance unchanged');
    assert.equal(input.masked.mask, snapshot.mask);
    assert.equal(input.history.states.length, snapshot.historyLength, 'no history entry added');
    assert.equal(input.history.currentIndex, snapshot.historyIndex);
    assert.equal(input.masked.maskedBlock('left').typedValue, snapshot.left);
    assert.equal(input.masked.maskedBlock('right').typedValue, snapshot.right);
    assert.equal(reconfigureEntry(input), undefined);

    // editing still works normally after failed switches
    selectRange(input, el, 6, 6); // end of '12/345'
    pressBackspace(input, el);
    typeChar(input, el, '9');
    assert.equal(el.value, '12/349');
    assert.equal(input.masked.maskedBlock('right').unmaskedValue, '349');
    assert.equal(input.history.states.length, snapshot.historyLength + 2);

    input._onUndo();
    assert.equal(input.masked.maskedBlock('right').unmaskedValue, '34');

    input.destroy();
  });

  it('records one history action and undo/redo restores layout, values and selection', function () {
    const { el, input } = createInput(SIMPLE_OPTS);
    for (const ch of '12345') typeChar(input, el, ch);
    selectRange(input, el, 1, 5);

    const lengthBefore = input.history.states.length;
    assert.equal(input.reconfigureBlocks(REORDERED_OPTS as any), true);
    assert.equal(input.history.states.length, lengthBefore + 1, 'exactly one history entry');
    assert.ok(reconfigureEntry(input), 'reconfigure entry stored');
    assert.equal(input.history.currentIndex, lengthBefore);

    let undoRedoEvents = 0;
    input.on('accept', () => ++undoRedoEvents);
    input.on('complete', () => ++undoRedoEvents);

    input._onUndo();
    assert.equal(input.history.currentIndex, lengthBefore - 1);
    assert.equal(input.masked.mask, 'left/right');
    assert.equal(el.value, '12/345');
    assert.equal(input.masked.maskedBlock('left').typedValue, '12');
    assert.equal(input.masked.maskedBlock('right').typedValue, '345');
    assert.equal(el.selectionStart, 1, 'old selection start restored');
    assert.equal(el.selectionEnd, 5, 'old selection end restored');

    input._onRedo();
    assert.equal(input.history.currentIndex, lengthBefore);
    assert.equal(input.masked.mask, 'right::left');
    assert.equal(el.value, '345::12');
    assert.equal(input.masked.maskedBlock('left').typedValue, '12');
    assert.equal(input.masked.maskedBlock('right').typedValue, '345');
    assert.equal(el.selectionStart, 2, 'new selection start restored');
    assert.equal(el.selectionEnd, 6, 'new selection end restored');
    assert.equal(undoRedoEvents, 0, 'undo/redo do not publish accept/complete');

    input.destroy();
  });

  it('interleaves normal edits with layout switches and drops the redo branch after undo+edit', function () {
    const { el, input } = createInput(SIMPLE_OPTS);
    for (const ch of '12345') typeChar(input, el, ch);
    assert.equal(el.value, '12/345');

    selectRange(input, el, 1, 5);
    assert.equal(input.reconfigureBlocks(REORDERED_OPTS as any), true);
    assert.equal(el.value, '345::12');
    assert.equal(el.selectionStart, 2);
    assert.equal(el.selectionEnd, 6);

    // normal editing in the new layout: delete the last digit of left, type 9
    selectRange(input, el, 7, 7); // end of '345::12'
    pressBackspace(input, el);
    assert.equal(input.masked.maskedBlock('left').unmaskedValue, '1');
    typeChar(input, el, '9');
    assert.equal(el.value, '345::19');
    assert.equal(input.masked.maskedBlock('left').unmaskedValue, '19');

    // undo the typed character
    input._onUndo();
    assert.equal(input.masked.mask, 'right::left');
    assert.equal(input.masked.maskedBlock('left').unmaskedValue, '1');

    // undo the backspace -> state right after the switch
    input._onUndo();
    assert.equal(input.masked.mask, 'right::left');
    assert.equal(el.value, '345::12');
    assert.equal(el.selectionStart, 2);
    assert.equal(el.selectionEnd, 6);

    // undo the layout switch -> old layout with all values and old selection
    input._onUndo();
    assert.equal(input.masked.mask, 'left/right');
    assert.equal(el.value, '12/345');
    assert.equal(input.masked.maskedBlock('left').typedValue, '12');
    assert.equal(input.masked.maskedBlock('right').typedValue, '345');
    assert.equal(el.selectionStart, 1);
    assert.equal(el.selectionEnd, 5);
    assert.ok(reconfigureEntry(input), 'switch entry still present in redo branch');

    // a normal edit after undo truncates the redo branch (including the switch)
    selectRange(input, el, 6, 6); // end of '12/345'
    pressBackspace(input, el);
    typeChar(input, el, '9');
    assert.equal(el.value, '12/349');
    assert.equal(input.masked.mask, 'left/right');

    assert.equal(input.history.currentIndex, input.history.states.length - 1);
    assert.equal(reconfigureEntry(input), undefined, 'redo branch with layout switch discarded');

    // redo at the tip is a no-op for the branch and keeps the edited state
    input._onRedo();
    assert.equal(input.masked.mask, 'left/right');
    assert.equal(el.value, '12/349');

    // ordinary undo still works in the restored old layout
    input._onUndo();
    assert.equal(input.masked.maskedBlock('right').unmaskedValue, '34');

    input.destroy();
  });

  it('keeps the original whole-value re-pour behavior for updateOptions', function () {
    const { el, input } = createInput(SIMPLE_OPTS);
    input.unmaskedValue = '12345';
    assert.equal(el.value, '12/345');

    // the legacy path rebuilds and re-pours the whole unmasked value,
    // re-segmenting 12345 against the new widths/order instead of migrating by name
    input.updateOptions({ mask: 'right::left' } as any);

    assert.equal(input.masked.mask, 'right::left');
    assert.equal(el.value, '123::45');
    assert.equal(input.masked.maskedBlock('right').typedValue, '123');
    assert.equal(input.masked.maskedBlock('left').typedValue, '45');

    // and the new explicit API still does the name-based migration on the same data
    const fresh = createInput(SIMPLE_OPTS);
    fresh.input.unmaskedValue = '12345';
    assert.equal(fresh.input.reconfigureBlocks(REORDERED_OPTS as any), true);
    assert.equal(fresh.el.value, '345::12');
    fresh.input.destroy();
    input.destroy();
  });

  it('is exposed on the IMask namespace and returns a boolean', function () {
    assert.equal(typeof IMask.InputMask.prototype.reconfigureBlocks, 'function');
    const { input } = createInput(SIMPLE_OPTS);
    const result = input.reconfigureBlocks(REORDERED_OPTS as any);
    assert.equal(typeof result, 'boolean');
    assert.equal(result, true);
    input.destroy();
  });

  it('supports fixed prefixes inside blocks and added blocks in the browser example layout', function () {
    // mirrors packages/imask/example-reconfigure-blocks.html
    const compact = {
      mask: 'line-seq',
      blocks: { line: { mask: '00' }, seq: { mask: '000' } },
      lazy: false,
    };
    const expanded = {
      mask: 'seq :: line :: chk',
      blocks: {
        seq: { mask: '000' },
        line: { mask: 'L-00' }, // fixed prefix inside the named block
        chk: { mask: '0' },       // newly added block
      },
      lazy: false,
    };

    const { el, input } = createInput(compact);
    input.unmaskedValue = '12345';
    assert.equal(el.value, '12-345');

    assert.equal(input.reconfigureBlocks(expanded as any), true);
    // seq keeps 345; line's typedValue 12 is re-formatted with its new L- prefix;
    // chk is a new empty required slot rendered as placeholder
    assert.equal(el.value, '345 :: L-12 :: _');
    assert.equal(input.masked.maskedBlock('seq').typedValue, '345');
    assert.equal(input.masked.maskedBlock('line').typedValue, '12');
    assert.equal(input.masked.maskedBlock('line').displayValue, 'L-12');
    assert.equal(input.masked.maskedBlock('chk').rawInputValue, '');

    // the example's "invalid toggle" button config duplicates a name -> false, unchanged
    const before = el.value;
    assert.equal(input.reconfigureBlocks({ mask: 'bad/bad', blocks: { bad: { mask: '00' } } } as any), false);
    assert.equal(el.value, before);
    assert.equal(input.masked.mask, 'seq :: line :: chk');

    // example undo/redo buttons go through the same history dispatch
    input._onUndo();
    assert.equal(input.masked.mask, 'line-seq');
    assert.equal(el.value, '12-345');
    input._onRedo();
    assert.equal(input.masked.mask, 'seq :: line :: chk');
    assert.equal(el.value, '345 :: L-12 :: _');

    input.destroy();
  });
});
