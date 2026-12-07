'use strict';

/**
 * Contract regression for the uploader `pendingImages` mode.
 *
 * Runs against the real bundled TypeScript Quill (support/runtime.cjs builds
 * packages/quill/src with the pinned esbuild-wasm) and the real jsdom
 * environment. FileReader is replaced with a controllable implementation so
 * completion order, failures and aborts are deterministic.
 *
 * Run: node --test support/*.test.cjs
 */

const { test, beforeEach, afterEach } = require('node:test');
const assert = require('node:assert/strict');
const { default: Quill, Delta, Range, dom } = require('./runtime.cjs');

const doc = dom.window.document;

/* ------------------------------------------------------------------ */
/* Controllable FileReader                                             */
/* ------------------------------------------------------------------ */

class ControlledFileReader {
  static instances = [];

  constructor() {
    this.readyState = 0; // EMPTY
    this.result = null;
    this.error = null;
    this.file = null;
    this.onload = null;
    this.onerror = null;
    this.onabort = null;
    ControlledFileReader.instances.push(this);
  }

  readAsDataURL(file) {
    this.file = file;
    this.readyState = 1; // LOADING
  }

  /** Resolve this reader exactly when the test chooses to. */
  load(dataUrl) {
    this.readyState = 2; // DONE
    this.result = dataUrl;
    if (typeof this.onload === 'function') {
      this.onload({ target: this });
    }
  }

  fail(message = 'read error') {
    this.readyState = 2;
    this.error = new Error(message);
    if (typeof this.onerror === 'function') {
      this.onerror({ target: this, error: this.error });
    }
  }

  abort() {
    this.readyState = 2;
    if (typeof this.onabort === 'function') {
      this.onabort({ target: this });
    }
  }
}

let originalFileReader;

beforeEach(() => {
  originalFileReader = globalThis.FileReader;
  ControlledFileReader.instances = [];
  Object.defineProperty(globalThis, 'FileReader', {
    value: ControlledFileReader,
    configurable: true,
    writable: true,
  });
});

afterEach(() => {
  Object.defineProperty(globalThis, 'FileReader', {
    value: originalFileReader,
    configurable: true,
    writable: true,
  });
});

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms));

function dataUrl(content, type = 'image/png') {
  return `data:${type};base64,${Buffer.from(String(content)).toString('base64')}`;
}

function imageFile(name, content, type = 'image/png') {
  return new File([String(content)], name, { type });
}

function makeEditor(options = {}) {
  const element = doc.createElement('div');
  doc.body.appendChild(element);
  const quill = new Quill(element, {
    modules: {
      history: { delay: 0, userOnly: options.userOnly === true },
      uploader: { pendingImages: true, ...(options.uploader || {}) },
    },
  });
  // Geometry/scroll is outside this headless contract; model/DOM/history run
  // for real.
  quill.scrollSelectionIntoView = () => {};
  return quill;
}

function uploaderOf(quill) {
  return quill.getModule('uploader');
}

function controllerOf(quill) {
  return uploaderOf(quill).pending;
}

function pendingOps(quill) {
  return quill
    .getContents()
    .ops.filter((op) => op.insert && typeof op.insert === 'object' &&
      typeof op.insert.pendingImage === 'string');
}

function pendingIds(quill) {
  return pendingOps(quill).map((op) => op.insert.pendingImage);
}

function imageUrls(quill) {
  return quill.getContents().ops
    .filter((op) => op.insert && typeof op.insert === 'object' && op.insert.image)
    .map((op) => op.insert.image);
}

function placeholderElements(quill) {
  return Array.from(quill.root.querySelectorAll('[data-pending-id]'));
}

function errorElements(quill) {
  return Array.from(quill.root.querySelectorAll('.ql-pending-image--error'));
}

function assertSingleBatchStep(quill) {
  assert.equal(quill.history.stack.undo.length, 1, 'exactly one undo step for the batch');
  assert.equal(quill.history.stack.redo.length, 0, 'nothing on redo yet');
}

function assertSelection(quill, index, length = 0) {
  const range = quill.getSelection();
  assert.ok(range != null, 'expected a non-null selection');
  assert.equal(range.index, index, `selection index expected ${index}`);
  assert.equal(range.length, length, `selection length expected ${length}`);
}

/* ------------------------------------------------------------------ */
/* 1. Immediate placeholders, identity, order, cursor, one history    */
/* ------------------------------------------------------------------ */

test('pending mode inserts one identity-stable placeholder per accepted file, in order, with cursor after the group', () => {
  const q = makeEditor();
  q.setText('AB');
  q.history.clear();
  q.setSelection(new Range(1, 0), Quill.sources.API);

  const files = [
    imageFile('a.png', 'alpha', 'image/png'),
    imageFile('b.jpg', 'beta', 'image/jpeg'),
  ];
  uploaderOf(q).upload(new Range(1, 0), files);

  // One FileReader started per file, in call order.
  assert.equal(ControlledFileReader.instances.length, 2);
  assert.equal(ControlledFileReader.instances[0].file, files[0]);
  assert.equal(ControlledFileReader.instances[1].file, files[1]);

  // Delta: the whole collapsed range at index 1 becomes two length-1 slots.
  const ids = pendingIds(q);
  assert.equal(ids.length, 2);
  assert.ok(ids[0] && ids[1] && ids[0] !== ids[1], 'slot identities are unique');
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { pendingImage: ids[0] } },
    { insert: { pendingImage: ids[1] } },
    { insert: 'B\n' },
  ]);

  // Independent identity also exists in the rendered DOM.
  const nodes = placeholderElements(q);
  assert.equal(nodes.length, 2);
  assert.deepEqual(nodes.map((node) => node.getAttribute('data-pending-id')), ids);
  assert.ok(nodes.every((node) => node.classList.contains('ql-pending-image')));
  assert.deepEqual(
    nodes.map((node) => node.getAttribute('data-pending-state')),
    ['pending', 'pending'],
  );
  assert.equal(nodes[0].querySelector('.ql-pending-image__label').textContent, '图片读取中…');
  assert.equal(nodes.every((node) => node.getAttribute('contenteditable') === 'false'), true);

  // Cursor sits immediately after the whole group (index 1 + 2 slots = 3).
  assertSelection(q, 3, 0);

  // The batch is a single independent history step.
  assertSingleBatchStep(q);
  assert.deepEqual(q.history.stack.undo[0].delta.ops, [{ retain: 1 }, { delete: 2 }]);

  // The controller remembers the batch and per-slot state by id.
  const controller = controllerOf(q);
  const batch = controller.batches.values().next().value;
  assert.equal(batch.slotIds.length, 2);
  assert.deepEqual(batch.slotIds, ids);
  assert.equal(controller.getSlot(ids[0]).status, 'pending');
  assert.equal(controller.getSlot(ids[1]).order, 1);
});

/* ------------------------------------------------------------------ */
/* 2. Out-of-order completion maps by identity, final order preserved  */
/* ------------------------------------------------------------------ */

test('out-of-order reads land in their own slots and final Delta keeps input order', () => {
  const q = makeEditor();
  q.setText('AB');
  q.history.clear();

  const urls = [dataUrl('one'), dataUrl('two', 'image/jpeg'), dataUrl('three')];
  const files = [
    imageFile('one.png', 'one'),
    imageFile('two.jpg', 'two', 'image/jpeg'),
    imageFile('three.png', 'three'),
  ];
  uploaderOf(q).upload(new Range(1, 0), files);
  const ids = pendingIds(q);

  // Complete in order 3 -> 1 -> 2 (indices 2, 0, 1).
  ControlledFileReader.instances[2].load(urls[2]);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { pendingImage: ids[0] } },
    { insert: { pendingImage: ids[1] } },
    { insert: { image: urls[2] } },
    { insert: 'B\n' },
  ]);
  assert.equal(q.root.querySelectorAll('img').length, 1);
  assert.equal(q.root.querySelector('img').getAttribute('src'), urls[2]);
  assert.deepEqual(pendingIds(q), [ids[0], ids[1]]);

  ControlledFileReader.instances[0].load(urls[0]);
  ControlledFileReader.instances[1].load(urls[1]);

  // Final document: input order of files, regardless of completion order.
  assert.deepEqual(imageUrls(q), urls);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { image: urls[0] } },
    { insert: { image: urls[1] } },
    { insert: { image: urls[2] } },
    { insert: 'B\n' },
  ]);
  assert.deepEqual(
    Array.from(q.root.querySelectorAll('img')).map((img) => img.getAttribute('src')),
    urls,
  );
  assert.equal(pendingIds(q).length, 0);

  // Completions only filled the one batch step.
  assert.equal(q.history.stack.undo.length, 1);
  assert.equal(q.history.stack.redo.length, 0);
});

/* ------------------------------------------------------------------ */
/* 3. Read failure / abort -> distinguishable error placeholders        */
/* ------------------------------------------------------------------ */

test('failed and aborted reads show distinct error slots while siblings finish', () => {
  const q = makeEditor();
  q.setText('AB');
  q.history.clear();

  const okUrl = dataUrl('ok', 'image/jpeg');
  const files = [
    imageFile('bad.png', 'bad'),
    imageFile('ok.jpg', 'ok', 'image/jpeg'),
    imageFile('gone.png', 'gone'),
  ];
  uploaderOf(q).upload(new Range(1, 0), files);
  const ids = pendingIds(q);

  ControlledFileReader.instances[0].fail('decode boom');
  ControlledFileReader.instances[1].load(okUrl);
  ControlledFileReader.instances[2].abort();

  // Only the successful file became a normal image embed readable by
  // getContents as a data URL.
  assert.deepEqual(imageUrls(q), [okUrl]);

  // The two failed slots keep their identities as pendingImage ops.
  assert.deepEqual(pendingIds(q), [ids[0], ids[2]]);
  assert.equal(controllerOf(q).getSlot(ids[0]).status, 'rejected');
  assert.equal(controllerOf(q).getSlot(ids[0]).error, 'decode boom');
  assert.equal(controllerOf(q).getSlot(ids[2]).status, 'rejected');
  assert.equal(controllerOf(q).getSlot(ids[2]).error, 'read aborted');

  // Distinguishable error rendering at exactly the right positions.
  const errors = errorElements(q);
  assert.equal(errors.length, 2);
  assert.deepEqual(errors.map((node) => node.getAttribute('data-pending-id')), [ids[0], ids[2]]);
  assert.equal(errors[0].getAttribute('data-pending-state'), 'error');
  assert.match(errors[0].textContent, /图片读取失败/);
  assert.match(errors[0].textContent, /decode boom/);
  assert.match(errors[1].textContent, /read aborted/);
  assert.ok(!errors.some((node) => node.querySelector('img')));

  // The successful slot is a real image at the middle position.
  const images = Array.from(q.root.querySelectorAll('img'));
  assert.equal(images.length, 1);
  assert.equal(images[0].getAttribute('src'), okUrl);

  // Still a single history step; undo removes the whole group including the
  // error slots, redo restores images and error states from remembered state.
  assert.equal(q.history.stack.undo.length, 1);
  q.history.undo();
  assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
  q.history.redo();
  assert.deepEqual(imageUrls(q), [okUrl]);
  const restoredErrors = errorElements(q);
  assert.deepEqual(
    restoredErrors.map((node) => node.getAttribute('data-pending-id')),
    [ids[0], ids[2]],
  );
  assert.match(restoredErrors[0].textContent, /decode boom/);
});

/* ------------------------------------------------------------------ */
/* 4. Typing before the group + completion does not move anyone        */
/* ------------------------------------------------------------------ */

for (const userOnly of [false, true]) {
  test(`typing before placeholders: late results land after XA and never steal selection (userOnly=${userOnly})`, () => {
    const q = makeEditor({ userOnly });
    q.setText('AB');
    q.history.clear();
    q.setSelection(new Range(1, 0), Quill.sources.API);

    const url1 = dataUrl('img-one');
    const url2 = dataUrl('img-two');
    uploaderOf(q).upload(new Range(1, 0), [
      imageFile('one.png', 'img-one'),
      imageFile('two.png', 'img-two'),
    ]);
    const ids = pendingIds(q);
    assert.equal(ids.length, 2);

    // User moves to the very beginning and types X while reads are pending.
    q.setSelection(new Range(0, 0), Quill.sources.USER);
    q.insertText(0, 'X', Quill.sources.USER);
    q.setSelection(new Range(1, 0), Quill.sources.USER); // caret after X
    assertSelection(q, 1, 0);
    const selectionBeforeCompletion = q.getSelection() ? { index: q.getSelection().index, length: q.getSelection().length } : null;

    // Second batch slot finishes first; then the first.
    ControlledFileReader.instances[1].load(url2);
    ControlledFileReader.instances[0].load(url1);

    // The canonical shape: XA, two images in file order, B.
    assert.deepEqual(q.getContents().ops, [
      { insert: 'XA' },
      { insert: { image: url1 } },
      { insert: { image: url2 } },
      { insert: 'B\n' },
    ]);
    assert.deepEqual(imageUrls(q), [url1, url2]);

    // Async completion must not take the user's current selection.
    assertSelection(q, selectionBeforeCompletion.index, selectionBeforeCompletion.length);

    // Two independent undo steps now: the batch and the X typing.
    assert.equal(q.history.stack.undo.length, 2);
    const [batchItem, typingItem] = q.history.stack.undo;
    assert.ok(batchItem.delta.ops.some((op) => op.delete === 2), 'batch step deletes its group');
    assert.ok(typingItem.delta.ops.some((op) => op.delete === 1), 'typing step is its own inverse');

    // Undo the typing first -> X gone, images untouched.
    q.history.undo();
    assert.deepEqual(q.getContents().ops, [
      { insert: 'A' },
      { insert: { image: url1 } },
      { insert: { image: url2 } },
      { insert: 'B\n' },
    ]);
    // Undo the batch -> original AB restored.
    q.history.undo();
    assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);

    // Redo both in order: batch first (redo stack LIFO), then X.
    q.history.redo();
    assert.deepEqual(imageUrls(q), [url1, url2]);
    q.history.redo();
    assert.deepEqual(q.getContents().ops, [
      { insert: 'XA' },
      { insert: { image: url1 } },
      { insert: { image: url2 } },
      { insert: 'B\n' },
    ]);
  });
}

/* ------------------------------------------------------------------ */
/* 5. Deleted slot: late result remembered, no resurrection; undo      */
/*    of the deletion restores the slot with its result                */
/* ------------------------------------------------------------------ */

test('a slot deleted by ordinary editing is not resurrected; undoing the deletion restores it with the remembered image', async () => {
  const q = makeEditor();
  q.setText('CD');
  q.history.clear();

  const url0 = dataUrl('slot-c');
  const url1 = dataUrl('slot-d');
  uploaderOf(q).upload(new Range(1, 0), [
    imageFile('c.png', 'slot-c'),
    imageFile('d.png', 'slot-d'),
  ]);
  const ids = pendingIds(q);
  assert.equal(ids.length, 2);

  // User deletes the first placeholder (Delta index 1) via a normal USER edit.
  q.deleteText(1, 1, Quill.sources.USER);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'C' },
    { insert: { pendingImage: ids[1] } },
    { insert: 'D\n' },
  ]);
  assert.equal(placeholderElements(q).map((n) => n.getAttribute('data-pending-id'))[0], ids[1]);
  assert.equal(q.history.stack.undo.length, 2, 'batch step + deletion step');

  // The deleted slot's read completes late. The result is remembered but
  // the deleted slot must not come back.
  ControlledFileReader.instances[0].load(url0);
  await tick();
  assert.equal(controllerOf(q).getSlot(ids[0]).status, 'fulfilled');
  assert.deepEqual(q.getContents().ops, [
    { insert: 'C' },
    { insert: { pendingImage: ids[1] } },
    { insert: 'D\n' },
  ]);
  assert.equal(pendingIds(q).includes(ids[0]), false);
  assert.equal(q.root.querySelectorAll('img').length, 0);

  // Undo the deletion: the same identity is restored and its already-known
  // result is materialized as a real image (no new read is started).
  const readersBeforeRestore = ControlledFileReader.instances.length;
  q.history.undo();
  await tick();
  assert.equal(ControlledFileReader.instances.length, readersBeforeRestore);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'C' },
    { insert: { image: url0 } },
    { insert: { pendingImage: ids[1] } },
    { insert: 'D\n' },
  ]);
  const restoredImg = q.root.querySelector('img');
  assert.equal(restoredImg.getAttribute('src'), url0);

  // The surviving pending slot completes normally.
  ControlledFileReader.instances[1].load(url1);
  await tick();
  assert.deepEqual(q.getContents().ops, [
    { insert: 'C' },
    { insert: { image: url0 } },
    { insert: { image: url1 } },
    { insert: 'D\n' },
  ]);

  // Stack at this point: undo=[batch], redo=[the deletion forward delta].
  // Redo the ordinary deletion (now removing the restored image slot), then
  // undo it: the identity-based restoration upgrades the remembered result.
  assert.equal(q.history.stack.undo.length, 1);
  assert.equal(q.history.stack.redo.length, 1);
  q.history.redo();
  assert.deepEqual(imageUrls(q), [url1]);
  q.history.undo();
  await tick();
  assert.deepEqual(imageUrls(q), [url0, url1]);

  // Undo the batch itself and redo it: the completed images come back.
  q.history.undo();
  assert.deepEqual(q.getContents().ops, [{ insert: 'CD\n' }]);
  q.history.redo();
  await tick();
  assert.deepEqual(imageUrls(q), [url0, url1]);
});

/* ------------------------------------------------------------------ */
/* 6. Replacing a formatted selection restores text AND formats         */
/* ------------------------------------------------------------------ */

test('replacing a bold range with placeholders keeps one step and undo restores the formatted text', () => {
  const q = makeEditor();
  q.setContents([
    { insert: 'A' },
    { insert: 'B', attributes: { bold: true } },
    { insert: '\n' },
  ]);
  assert.equal(q.root.querySelector('strong')?.textContent, 'B');
  assert.ok(
    q.getContents().ops.some((op) => op.insert === 'B' && op.attributes?.bold === true),
    'bold format is present before upload',
  );
  q.history.clear();

  const url1 = dataUrl('bold-replace-1');
  const url2 = dataUrl('bold-replace-2');
  // Range(1,1) selects exactly the bold "B".
  uploaderOf(q).upload(new Range(1, 1), [
    imageFile('r1.png', 'bold-replace-1'),
    imageFile('r2.png', 'bold-replace-2'),
  ]);
  const ids = pendingIds(q);
  assert.equal(ids.length, 2);

  // The formatted selection (and its <strong>) is gone, replaced by the group.
  assert.equal(q.root.querySelector('strong'), null);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { pendingImage: ids[0] } },
    { insert: { pendingImage: ids[1] } },
    { insert: '\n' },
  ]);

  // The recorded batch inverse carries the original formatted ops.
  const batchInverse = q.history.stack.undo[0].delta.ops;
  assert.ok(
    batchInverse.some((op) => op.insert === 'B' && op.attributes?.bold === true),
    'undo delta restores the replaced text with its format',
  );
  assert.equal(q.history.stack.undo.length, 1);

  ControlledFileReader.instances[0].load(url1);
  ControlledFileReader.instances[1].load(url2);
  assert.deepEqual(imageUrls(q), [url1, url2]);

  q.history.undo();
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: 'B', attributes: { bold: true } },
    { insert: '\n' },
  ]);
  assert.equal(q.root.querySelector('strong')?.textContent, 'B');

  q.history.redo();
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { image: url1 } },
    { insert: { image: url2 } },
    { insert: '\n' },
  ]);
});

/* ------------------------------------------------------------------ */
/* 7. Two interleaved batches; the second batch finishes first        */
/* ------------------------------------------------------------------ */

test('two consecutive batches keep separate identities and steps even when the later batch completes first', () => {
  const q = makeEditor();
  q.setText('AB');
  q.history.clear();

  const a1 = dataUrl('A1');
  const a2 = dataUrl('A2');
  const b1 = dataUrl('B1');
  const b2 = dataUrl('B2');

  // Batch A: after "A".
  uploaderOf(q).upload(new Range(1, 0), [imageFile('a1.png', 'A1'), imageFile('a2.png', 'A2')]);
  const idsA = pendingIds(q);
  assert.deepEqual(idsA.length, 2);
  assert.equal(q.history.stack.undo.length, 1);

  // Batch B: at the end of the text line (before the terminal newline).
  const endRange = new Range(q.getLength() - 1, 0);
  uploaderOf(q).upload(endRange, [imageFile('b1.png', 'B1'), imageFile('b2.png', 'B2')]);
  const idsB = pendingIds(q).slice(2);
  assert.equal(idsB.length, 2);
  assert.notEqual(idsA[0], idsB[0]);
  assert.equal(q.history.stack.undo.length, 2, 'each call is its own undo step');

  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { pendingImage: idsA[0] } },
    { insert: { pendingImage: idsA[1] } },
    { insert: 'B' },
    { insert: { pendingImage: idsB[0] } },
    { insert: { pendingImage: idsB[1] } },
    { insert: '\n' },
  ]);

  // Complete batch B first, in reverse, then batch A in reverse.
  ControlledFileReader.instances[3].load(b2); // B slot 2
  ControlledFileReader.instances[2].load(b1); // B slot 1
  assert.deepEqual(imageUrls(q), [b1, b2]);
  assert.deepEqual(pendingIds(q), idsA);

  ControlledFileReader.instances[1].load(a2); // A slot 2
  ControlledFileReader.instances[0].load(a1); // A slot 1

  // Final order is A-group, B-group with each batch's file order intact.
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { image: a1 } },
    { insert: { image: a2 } },
    { insert: 'B' },
    { insert: { image: b1 } },
    { insert: { image: b2 } },
    { insert: '\n' },
  ]);
  assert.deepEqual(imageUrls(q), [a1, a2, b1, b2]);

  // Undo the later batch (top step) only removes B's group.
  q.history.undo();
  assert.deepEqual(imageUrls(q), [a1, a2]);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'A' },
    { insert: { image: a1 } },
    { insert: { image: a2 } },
    { insert: 'B\n' },
  ]);
  // Undo batch A restores the original document.
  q.history.undo();
  assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
  // Redo both.
  q.history.redo();
  assert.deepEqual(imageUrls(q), [a1, a2]);
  q.history.redo();
  assert.deepEqual(imageUrls(q), [a1, a2, b1, b2]);
});

/* ------------------------------------------------------------------ */
/* 8. Undo while waiting, late results remembered, redo restores       */
/*    images/error/pending without restarting reads (both userOnly)    */
/* ------------------------------------------------------------------ */

for (const userOnly of [false, true]) {
  test(`undo during pending, late settle then redo restores mixed states without new reads (userOnly=${userOnly})`, async () => {
    const q = makeEditor({ userOnly });
    q.setText('AB');
    q.history.clear();

    const okUrl = dataUrl('late-ok');
    uploaderOf(q).upload(new Range(1, 0), [
      imageFile('late-ok.png', 'late-ok'),
      imageFile('late-bad.png', 'late-bad'),
    ]);
    const ids = pendingIds(q);
    assert.equal(q.history.stack.undo.length, 1);

    // Undo the insertion before any read completes.
    q.history.undo();
    assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
    assert.equal(q.history.stack.redo.length, 1);

    // Late outcomes arrive while the batch is absent from the document.
    ControlledFileReader.instances[0].load(okUrl);
    ControlledFileReader.instances[1].fail('late failure');
    await tick();
    assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }], 'late results must not edit the undone document');
    assert.equal(controllerOf(q).getSlot(ids[0]).status, 'fulfilled');
    assert.equal(controllerOf(q).getSlot(ids[1]).status, 'rejected');

    const readersAtRedo = ControlledFileReader.instances.length;
    q.history.redo();
    await tick();

    // Redo restores the fulfilled slot as a real image and the failed slot
    // as the same-id error placeholder; the pending set is empty here because
    // both files settled, but no reader was restarted.
    assert.equal(ControlledFileReader.instances.length, readersAtRedo);
    assert.deepEqual(q.getContents().ops, [
      { insert: 'A' },
      { insert: { image: okUrl } },
      { insert: { pendingImage: ids[1] } },
      { insert: 'B\n' },
    ]);
    const errors = errorElements(q);
    assert.equal(errors.length, 1);
    assert.equal(errors[0].getAttribute('data-pending-id'), ids[1]);
    assert.match(errors[0].textContent, /late failure/);
    assert.equal(q.root.querySelector('img').getAttribute('src'), okUrl);

    // Another undo/redo cycle keeps the restored states.
    q.history.undo();
    assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
    q.history.redo();
    await tick();
    assert.deepEqual(imageUrls(q), [okUrl]);
    assert.equal(errorElements(q).map((n) => n.getAttribute('data-pending-id'))[0], ids[1]);

    // Ordinary USER typing after restoration is its own step in both modes.
    q.insertText(q.getLength() - 1, 'Z', Quill.sources.USER);
    assert.equal(q.history.stack.undo.length, 2);
    q.history.undo(); // remove Z
    q.history.undo(); // remove batch
    assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
    q.history.redo(); // batch
    q.history.redo(); // Z
    assert.equal(q.getText().includes('Z'), true);
    assert.deepEqual(imageUrls(q), [okUrl]);
  });
}

test('redo of a still-pending batch keeps the original waiting slots and never starts duplicate reads', async () => {
  const q = makeEditor();
  q.setText('AB');
  q.history.clear();
  uploaderOf(q).upload(new Range(1, 0), [imageFile('wait.png', 'wait')]);
  const id = pendingIds(q)[0];

  q.history.undo();
  assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
  const readersAfterUndo = ControlledFileReader.instances.length;

  q.history.redo();
  await tick();
  assert.equal(ControlledFileReader.instances.length, readersAfterUndo, 'no new FileReader on redo');
  assert.deepEqual(pendingIds(q), [id]);
  const node = placeholderElements(q)[0];
  assert.equal(node.getAttribute('data-pending-id'), id);
  assert.equal(node.getAttribute('data-pending-state'), 'pending');
  assert.equal(controllerOf(q).getSlot(id).status, 'pending');

  // Completing the original reader still resolves the re-materialized slot.
  ControlledFileReader.instances[0].load(dataUrl('wait-done'));
  await tick();
  assert.deepEqual(imageUrls(q), [dataUrl('wait-done')]);
});

/* ------------------------------------------------------------------ */
/* 9. Range validation rejects before reads or document mutation       */
/* ------------------------------------------------------------------ */

test('invalid ranges are rejected before FileReader creation and before any content change', () => {
  const q = makeEditor();
  q.setText('AB'); // length 3: A=0 B=1 \n=2
  q.history.clear();
  const uploader = uploaderOf(q);
  const file = imageFile('x.png', 'x');

  const invalidRanges = [
    new Range(2, 1), // deletes the terminal newline
    new Range(3, 1), // beyond the document
    new Range(0, 4), // spans past the end
    new Range(-1, 0), // negative start
    new Range(3, 0), // collapsed after the terminal newline
    null,
  ];

  for (const range of invalidRanges) {
    const beforeOps = JSON.stringify(q.getContents().ops);
    const beforeReaders = ControlledFileReader.instances.length;
    assert.throws(
      () => uploader.upload(range, [file]),
      /pendingImages/,
      `expected rejection for ${JSON.stringify(range)}`,
    );
    assert.equal(JSON.stringify(q.getContents().ops), beforeOps, 'document unchanged');
    assert.equal(ControlledFileReader.instances.length, beforeReaders, 'no read started');
  }
  assert.deepEqual(q.getContents().ops, [{ insert: 'AB\n' }]);
  assert.equal(q.history.stack.undo.length, 0);

  // Boundary-valid ranges are accepted: collapsed at the newline position and
  // a selection covering both letters but not the newline.
  uploader.upload(new Range(2, 0), [file]);
  assert.equal(ControlledFileReader.instances.length, 1);
  assert.equal(pendingIds(q).length, 1);
});

/* ------------------------------------------------------------------ */
/* 10. MIME filtering in pending mode                                  */
/* ------------------------------------------------------------------ */

test('pending mode only accepts MIME types configured in uploader.mimetypes', () => {
  const q = makeEditor();
  q.setText('MIME');
  q.history.clear();
  const uploader = uploaderOf(q);

  uploader.upload(new Range(1, 0), [
    new File(['plain'], 'note.txt', { type: 'text/plain' }),
    new File(['gif'], 'anim.gif', { type: 'image/gif' }), // not in defaults
  ]);
  assert.deepEqual(q.getContents().ops, [{ insert: 'MIME\n' }]);
  assert.equal(ControlledFileReader.instances.length, 0);
  assert.equal(q.history.stack.undo.length, 0, 'no acceptable files -> no history step');

  uploader.upload(new Range(1, 0), [
    imageFile('p.png', 'p'),
    imageFile('j.jpg', 'j', 'image/jpeg'),
  ]);
  assert.equal(ControlledFileReader.instances.length, 2);
  assert.equal(pendingIds(q).length, 2);

  // A custom mimetypes list is honored as well.
  const q2 = makeEditor({ uploader: { mimetypes: ['image/gif'] } });
  q2.setText('GIF');
  q2.history.clear();
  uploaderOf(q2).upload(new Range(0, 0), [
    new File(['gif'], 'a.gif', { type: 'image/gif' }),
    imageFile('b.png', 'b'),
  ]);
  assert.equal(ControlledFileReader.instances.length, 3, 'only the gif is read across both editors');
  assert.equal(pendingIds(q2).length, 1);
});

/* ------------------------------------------------------------------ */
/* 11. Paste and drop funnel through uploader.upload -> pending mode   */
/* ------------------------------------------------------------------ */

test('paste of image files routes through uploader.upload into pending placeholders', () => {
  const q = makeEditor();
  q.setText('PASTE');
  q.history.clear();
  q.setSelection(new Range(2, 0), Quill.sources.API);

  const files = [imageFile('p1.png', 'p1'), imageFile('p2.png', 'p2')];
  const fakeEvent = {
    defaultPrevented: false,
    preventDefault() {},
    clipboardData: {
      getData: (key) => (key === 'text/html' || key === 'text/plain' ? '' : ''),
      files,
    },
  };

  q.clipboard.onCapturePaste(fakeEvent);

  const ids = pendingIds(q);
  assert.equal(ids.length, 2);
  assert.deepEqual(q.getContents().ops, [
    { insert: 'PA' },
    { insert: { pendingImage: ids[0] } },
    { insert: { pendingImage: ids[1] } },
    { insert: 'STE\n' },
  ]);
  assert.equal(ControlledFileReader.instances.length, 2);
});

test('drop of image files resolves the caret range and routes through uploader.upload', () => {
  const q = makeEditor();
  q.setText('DROP');
  q.history.clear();

  const textNode = q.root.querySelector('p')?.firstChild;
  assert.equal(textNode?.nodeType, doc.TEXT_NODE);
  assert.equal(textNode.data, 'DROP');

  const nativeRange = doc.createRange();
  nativeRange.setStart(textNode, 2); // between "DR" and "OP"
  nativeRange.setEnd(textNode, 2);

  const originalCaretRangeFromPoint = doc.caretRangeFromPoint;
  doc.caretRangeFromPoint = () => nativeRange;
  try {
    const file = imageFile('drop.png', 'drop');
    const event = new dom.window.Event('drop', { bubbles: true, cancelable: true });
    Object.defineProperty(event, 'dataTransfer', {
      value: { files: [file] },
      configurable: true,
    });
    q.root.dispatchEvent(event);

    const ids = pendingIds(q);
    assert.equal(ids.length, 1);
    assert.deepEqual(q.getContents().ops, [
      { insert: 'DR' },
      { insert: { pendingImage: ids[0] } },
      { insert: 'OP\n' },
    ]);
    assert.equal(ControlledFileReader.instances.length, 1);
    assert.equal(placeholderElements(q)[0].getAttribute('data-pending-id'), ids[0]);
  } finally {
    if (originalCaretRangeFromPoint == null) {
      delete doc.caretRangeFromPoint;
    } else {
      doc.caretRangeFromPoint = originalCaretRangeFromPoint;
    }
  }
});

/* ------------------------------------------------------------------ */
/* 12. pendingImages default off: original handler behavior preserved  */
/* ------------------------------------------------------------------ */

test('pendingImages defaults to false and keeps the custom handler path untouched', () => {
  const calls = [];
  const element = doc.createElement('div');
  doc.body.appendChild(element);
  const q = new Quill(element, {
    modules: {
      history: { delay: 0 },
      uploader: {
        pendingImages: false,
        handler(range, files) {
          calls.push({
            index: range.index,
            length: range.length,
            types: files.map((file) => file.type),
            order: files.map((file) => file.name),
          });
        },
      },
    },
  });
  q.scrollSelectionIntoView = () => {};
  q.setText('HANDLER');
  q.history.clear();

  uploaderOf(q).upload(new Range(2, 0), [
    imageFile('ok.png', 'ok'),
    new File(['txt'], 'note.txt', { type: 'text/plain' }),
    imageFile('ok2.jpeg', 'ok2', 'image/jpeg'),
  ]);

  assert.equal(calls.length, 1, 'custom handler is invoked exactly once');
  assert.deepEqual(calls[0], {
    index: 2,
    length: 0,
    types: ['image/png', 'image/jpeg'],
    order: ['ok.png', 'ok2.jpeg'],
  });
  assert.equal(uploaderOf(q).pending, null, 'pending controller is never created in legacy mode');
  assert.deepEqual(q.getContents().ops, [{ insert: 'HANDLER\n' }], 'custom handler owns the edit');
  assert.equal(ControlledFileReader.instances.length, 0, 'pending pipeline did not read');
});

test('pendingImages defaults to disabled unless explicitly opted in', () => {
  const element = doc.createElement('div');
  doc.body.appendChild(element);
  const legacy = new Quill(element, { modules: { history: { delay: 0 } } });
  legacy.scrollSelectionIntoView = () => {};
  assert.equal(uploaderOf(legacy).options.pendingImages, false);
  assert.equal(uploaderOf(legacy).pending, null);

  // The helper used by every pending-mode test explicitly opts in.
  const optedIn = makeEditor();
  assert.equal(uploaderOf(optedIn).options.pendingImages, true);
  uploaderOf(optedIn).upload(new Range(0, 0), [imageFile('opt.png', 'opt')]);
  assert.equal(controllerOf(optedIn) != null, true);
  assert.equal(pendingIds(optedIn).length, 1);
});
