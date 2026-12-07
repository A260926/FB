// Real-browser tests for app/async-cut.mjs.
//
// Executed by task_support/page.mjs inside Chrome with the unmodified Trix
// UMD loaded by task_support/page.html. Every case mounts the real
// mountDesk/Trix stack (no hand-written editor DOM) and drives the real
// controller returned by createAsyncCut / desk.cut().

import { mountDesk } from '../app/desk.mjs';
import { createAsyncCut, DisposedError } from '../app/async-cut.mjs';

const DEFAULT_HTML = '<div>Alpha <strong>bravo</strong> charlie</div><div>Second line</div>';

const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms));

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

function mountHost() {
  const host = document.createElement('section');
  host.dataset.asyncCutTest = '1';
  document.body.appendChild(host);
  return host;
}

// Mount a real desk with a controllable writer. By default every write records
// its payload and returns a pending promise whose controller is exposed.
async function mountTestDesk(options = {}) {
  const host = mountHost();
  const writes = [];
  const write =
    options.write ??
    ((payload) => {
      const d = deferred();
      writes.push({ payload, d });
      return d.promise;
    });
  const desk = await mountDesk(host, { html: options.html ?? DEFAULT_HTML, write });
  return { host, desk, writes };
}

async function disposeTestDesk(mounted) {
  try {
    mounted.desk.dispose();
  } catch {
    /* already disposed */
  }
  mounted.host.remove();
  await tick();
}

const textOf = (desk) => desk.editor.getDocument().toString();

function rangeOfText(text, needle) {
  const start = text.indexOf(needle);
  if (start < 0) throw new Error('test fixture text not found: ' + needle + ' in ' + JSON.stringify(text));
  return [start, start + needle.length];
}

function dispatchComposition(element, type, data = '') {
  const Ctor = globalThis.CompositionEvent ?? Event;
  const event = new Ctor(type, { bubbles: true, cancelable: true, data });
  element.dispatchEvent(event);
}

async function settleWrite(mounted, index = 0) {
  const record = mounted.writes[index];
  record.d.resolve();
  await tick();
  return record;
}

// ---------------------------------------------------------------------------
// TestPayload: snapshot contents, Trix serialization rules, guards, binding.
// ---------------------------------------------------------------------------

export async function TestPayload(check) {
  // 1. Formatted single-block selection: exact payload shape and formatting.
  {
    const html = '<div>One <strong>bold</strong> and <em>italic</em> end</div><div>Second line</div>';
    const mounted = await mountTestDesk({ html });
    const { desk } = mounted;
    desk.element.focus();
    const text = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(text, 'bold'));

    const cutPromise = desk.cut();
    check(mounted.writes.length, 1, 'payload: write invoked once in the click stack');
    const payload = mounted.writes[0].payload;
    check(Object.keys(payload).sort(), ['text/html', 'text/plain'], 'payload: only the two clipboard types');
    check(typeof payload['text/plain'], 'string', 'payload: plain is a string');
    check(typeof payload['text/html'], 'string', 'payload: html is a string');
    check(payload['text/plain'], 'bold', 'payload: plain keeps selected text and drops Trix trailing LF');
    check(payload['text/html'].includes('<strong>bold</strong>'), true, 'payload: html retains original format');
    check(payload['text/html'].includes('One'), false, 'payload: html excludes unselected prefix');
    check(payload['text/html'].includes('italic'), false, 'payload: html excludes unselected neighbor');
    check(payload['text/html'].includes('end'), false, 'payload: html excludes unselected suffix');

    // The captured strings must not alias later document state.
    desk.editor.loadHTML('<div>totally different body</div>');
    check(payload['text/plain'], 'bold', 'payload: plain snapshot is stable after reload');
    check(payload['text/html'].includes('<strong>bold</strong>'), true, 'payload: html snapshot is stable after reload');

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'copied', 'payload: reloaded body makes settlement copy-only');
    check(result.reason, 'edited', 'payload: same/changed reload reports edited');
    await disposeTestDesk(mounted);
  }

  // 2. Cross-block selection: internal line break preserved, one trailing LF gone.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const text = textOf(desk);
    const start = text.indexOf('charlie');
    const end = text.indexOf('Second line') + 'Second line'.length;
    const range = [start, end];
    desk.editor.setSelectedRange(range);

    const cutPromise = desk.cut();
    const payload = mounted.writes[0].payload;
    check(
      payload['text/plain'],
      'charlie\nSecond line',
      'payload: cross-block plain keeps the block break and strips exactly one trailing LF'
    );
    check(payload['text/html'].includes('charlie'), true, 'payload: cross-block html has first block text');
    check(payload['text/html'].includes('Second line'), true, 'payload: cross-block html has second block text');
    check(payload['text/html'].includes('<strong>bravo</strong>'), false, 'payload: cross-block selection excludes unselected formatted word');

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'cut', 'payload: cross-block cut is eligible');
    check(result.range, range, 'payload: returned range is the trigger half-open range');
    check(textOf(desk).includes('bravo'), true, 'payload: cross-block cut leaves the unselected first word');
    check(textOf(desk).includes('charlie'), false, 'payload: cross-block cut removes selected first-part');
    await disposeTestDesk(mounted);
  }

  // 3. Empty / collapsed selections never call write.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([0, 0]);
    const first = await desk.cut();
    check(first, { status: 'empty' }, 'payload: collapsed start returns empty');
    check(mounted.writes.length, 0, 'payload: empty selection does not call write');

    desk.editor.setSelectedRange([7, 7]);
    const second = await desk.cut();
    check(second, { status: 'empty' }, 'payload: collapsed middle returns empty');
    check(mounted.writes.length, 0, 'payload: second empty selection still no write');
    await disposeTestDesk(mounted);
  }

  // 4. Active IME composition blocks the cut without writing.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    dispatchComposition(desk.element, 'compositionstart', '');
    const blocked = await desk.cut();
    check(blocked, { status: 'blocked' }, 'payload: composing selection returns blocked');
    check(mounted.writes.length, 0, 'payload: blocked cut does not call write');
    dispatchComposition(desk.element, 'compositionend', '');
    await tick();
    await disposeTestDesk(mounted);
  }

  // 5. Construction validation and single-controller binding.
  {
    let typeError = null;
    try {
      createAsyncCut({ element: null, write: () => {} });
    } catch (error) {
      typeError = error;
    }
    check(typeError instanceof TypeError, true, 'payload: missing element throws TypeError');

    typeError = null;
    try {
      createAsyncCut({ element: document.createElement('div'), write: () => {} });
    } catch (error) {
      typeError = error;
    }
    check(typeError instanceof TypeError, true, 'payload: non-trix element throws TypeError');

    const mounted = await mountTestDesk();
    const { desk } = mounted;
    typeError = null;
    try {
      createAsyncCut({ element: desk.element, write: null });
    } catch (error) {
      typeError = error;
    }
    check(typeError instanceof TypeError, true, 'payload: missing write throws TypeError');

    let duplicate = null;
    try {
      createAsyncCut({ element: desk.element, write: () => Promise.resolve() });
    } catch (error) {
      duplicate = error;
    }
    check(duplicate instanceof Error, true, 'payload: duplicate active controller throws Error');
    check(duplicate instanceof TypeError, false, 'payload: duplicate binding is not a TypeError');

    desk.cutter.dispose();
    check(desk.cutter.state(), 'disposed', 'payload: disposed controller reports disposed');
    const rebound = createAsyncCut({ element: desk.element, write: () => Promise.resolve() });
    check(rebound.state(), 'idle', 'payload: element can be rebound after dispose');
    rebound.dispose();
    check(rebound.state(), 'disposed', 'payload: rebound controller disposes');
    await disposeTestDesk(mounted);
  }

  // 6. The desk's real data-cut button drives the same controller as desk.cut().
  {
    const mounted = await mountTestDesk();
    const { desk, host } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const button = host.querySelector('[data-cut]');
    check(!!button, true, 'payload: mountDesk renders the data-cut button');

    button.click();
    check(mounted.writes.length, 1, 'payload: data-cut click calls the shared writer once');
    check(desk.cutter.state(), 'writing', 'payload: button click moves the shared controller to writing');
    const sharedBusy = await desk.cut();
    check(sharedBusy, { status: 'busy' }, 'payload: desk.cut shares the button-bound controller');

    mounted.writes[0].d.resolve();
    await tick();
    await tick();
    check(desk.cutter.state(), 'idle', 'payload: button-driven cut settles to idle');
    check(textOf(desk), 'Alpha  charlie\nSecond line\n', 'payload: button-driven cut deletes the original range');
    check(desk.status.textContent.includes('cut'), true, 'payload: desk status output reports the cut result');
    await disposeTestDesk(mounted);
  }
}

// ---------------------------------------------------------------------------
// TestEligibility: busy/reentrancy, write failures, invalidation rules,
// dispose/detach settlement.
// ---------------------------------------------------------------------------

export async function TestEligibility(check) {
  // 1. Busy while writing: one external write, no queue.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));

    const first = desk.cut();
    check(mounted.writes.length, 1, 'eligibility: immediate write');
    check(desk.cutter.state(), 'writing', 'eligibility: state is writing before settlement');
    const busy = await desk.cut();
    check(busy, { status: 'busy' }, 'eligibility: second cut while pending is busy');
    check(mounted.writes.length, 1, 'eligibility: busy cut starts no second write');
    const busy2 = await desk.cut();
    check(busy2, { status: 'busy' }, 'eligibility: repeated triggers stay busy');

    mounted.writes[0].d.resolve();
    const result = await first;
    check(result.status, 'cut', 'eligibility: first cut succeeds when unchanged');
    check(desk.cutter.state(), 'idle', 'eligibility: state returns idle');
    await disposeTestDesk(mounted);
  }

  // 2. Synchronous reentrancy from inside write sees busy.
  {
    const d = deferred();
    let reentrantResult = null;
    let calls = 0;
    let desk;
    const host = mountHost();
    desk = await mountDesk(host, {
      html: DEFAULT_HTML,
      write: () => {
        calls++;
        reentrantResult = desk.cut();
        return d.promise;
      },
    });
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));

    const outer = desk.cut();
    check(calls, 1, 'eligibility: reentrant write still single call');
    const reentrant = await reentrantResult;
    check(reentrant, { status: 'busy' }, 'eligibility: write callback reentry gets busy');
    check(calls, 1, 'eligibility: reentry does not issue another write');

    d.resolve();
    const result = await outer;
    check(result.status, 'cut', 'eligibility: reentrant case still cuts after resolve');
    desk.dispose();
    host.remove();
    await tick();
  }

  // 3. Synchronous write throw is handed back unchanged; no mutation/history.
  {
    const denied = new Error('SyncWriteDenied');
    let calls = 0;
    const host = mountHost();
    const desk = await mountDesk(host, {
      html: DEFAULT_HTML,
      write: () => {
        calls++;
        throw denied;
      },
    });
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const before = textOf(desk);

    const cutPromise = desk.cut();
    const error = await cutPromise.then(
      () => null,
      (e) => e
    );
    check(error === denied, true, 'eligibility: synchronous throw propagates the same error object');
    check(calls, 1, 'eligibility: throwing write was attempted once');
    check(desk.cutter.state(), 'idle', 'eligibility: state idle after sync failure');
    check(textOf(desk), before, 'eligibility: sync throw leaves body unchanged');
    check(desk.editor.canUndo(), false, 'eligibility: sync throw records no undo entry');
    await desk.dispose();
    host.remove();
    await tick();
  }

  // 4. Async rejection propagates the same error and preserves an existing redo branch.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    // Build a redo branch with the real Trix history: record, edit, undo.
    desk.editor.setSelectedRange([0, 0]);
    desk.editor.recordUndoEntry('setup edit');
    desk.editor.insertString('z');
    desk.editor.undo();
    check(desk.editor.canRedo(), true, 'eligibility: fixture has a redo branch');
    const redoTextBefore = textOf(desk);
    check(redoTextBefore.startsWith('z'), false, 'eligibility: setup undo removed the fixture edit');

    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const cutPromise = desk.cut();
    const denied = new Error('AsyncWriteDenied');
    mounted.writes[0].d.reject(denied);
    const error = await cutPromise.then(
      () => null,
      (e) => e
    );
    check(error === denied, true, 'eligibility: async rejection propagates the same write error');
    check(desk.cutter.state(), 'idle', 'eligibility: idle after rejection');
    check(textOf(desk), redoTextBefore, 'eligibility: rejection leaves body unchanged');
    check(desk.editor.canRedo(), true, 'eligibility: rejected cut does not clear the redo branch');
    desk.editor.redo();
    check(textOf(desk).startsWith('z'), true, 'eligibility: preserved redo still restores the older edit');
    await disposeTestDesk(mounted);
  }

  // 5. Any body edit during pending -> copied/edited, body and history untouched by cut.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(original, 'bravo'));
    const cutPromise = desk.cut();

    desk.editor.setSelectedRange([0, 0]);
    desk.editor.insertString('prefix-edit ');
    await tick();

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result, { status: 'copied', reason: 'edited' }, 'eligibility: edit while pending -> copied/edited');
    check(textOf(desk), 'prefix-edit ' + original, 'eligibility: edited body is preserved, original range not deleted');
    check(textOf(desk).includes('bravo'), true, 'eligibility: original selected word remains');
    await disposeTestDesk(mounted);
  }

  // 6. ABA: edit then undo back to identical text never regains eligibility.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(original, 'bravo'));
    const cutPromise = desk.cut();

    desk.editor.recordUndoEntry('aba boundary');
    desk.editor.setSelectedRange([0, 0]);
    desk.editor.insertString('x');
    check(textOf(desk).startsWith('x'), true, 'eligibility: ABA insert applied');
    desk.editor.undo();
    check(textOf(desk), original, 'eligibility: ABA undo restores identical string');

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'copied', 'eligibility: ABA cut is copy-only');
    check(result.reason, 'edited', 'eligibility: ABA keeps edited reason despite identical text');
    check(textOf(desk), original, 'eligibility: ABA body stays exactly the original');
    await disposeTestDesk(mounted);
  }

  // 7. Reload (even identical HTML) starts new history and invalidates.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const cutPromise = desk.cut();

    desk.editor.loadHTML(DEFAULT_HTML);
    await tick();
    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result, { status: 'copied', reason: 'edited' }, 'eligibility: same-content reload invalidates deletion');
    check(textOf(desk), 'Alpha bravo charlie\nSecond line\n', 'eligibility: reloaded body is the original document');
    check(textOf(desk).includes('bravo'), true, 'eligibility: reloaded body keeps the word');
    await disposeTestDesk(mounted);
  }

  // 8. compositionstart during pending invalidates permanently (even with an edit after).
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(original, 'bravo'));
    const cutPromise = desk.cut();

    dispatchComposition(desk.element, 'compositionstart', '');
    // Simulate composition committing text at the caret (collapsed, so the
    // trigger range itself is not overwritten by this test edit).
    desk.editor.setSelectedRange([0, 0]);
    desk.editor.insertString('committed ');
    await tick();

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result, { status: 'copied', reason: 'composition' }, 'eligibility: compositionstart invalidates with composition precedence over edit');
    check(textOf(desk).includes('bravo'), true, 'eligibility: composition-invalidated cut does not delete');
    check(textOf(desk).startsWith('committed '), true, 'eligibility: composition text edit is preserved');
    await disposeTestDesk(mounted);
  }

  // 9. dispose during pending: old promise settles copied/disposed, no mutation, rebind works.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(original, 'bravo'));
    const cutPromise = desk.cut();
    check(desk.cutter.state(), 'writing', 'eligibility: writing before dispose');

    desk.cutter.dispose();
    check(desk.cutter.state(), 'disposed', 'eligibility: dispose flips state to disposed');
    const afterDispose = await desk.cut().then(
      () => null,
      (e) => e
    );
    check(afterDispose instanceof DisposedError, true, 'eligibility: cut after dispose rejects with DisposedError');
    check(afterDispose.name, 'DisposedError', 'eligibility: DisposedError name is exact');

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result, { status: 'copied', reason: 'disposed' }, 'eligibility: in-flight write success after dispose reports copied/disposed');
    check(textOf(desk), original, 'eligibility: disposed controller never mutates the editor');

    const rebound = createAsyncCut({ element: desk.element, write: () => Promise.resolve() });
    check(rebound.state(), 'idle', 'eligibility: new controller binds after dispose');
    rebound.dispose();
    await disposeTestDesk(mounted);
  }

  // 10. Write rejection after dispose still rejects the old promise with the same error.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const cutPromise = desk.cut();
    desk.cutter.dispose();
    const denied = new Error('AfterDisposeDenied');
    mounted.writes[0].d.reject(denied);
    const error = await cutPromise.then(
      () => null,
      (e) => e
    );
    check(error === denied, true, 'eligibility: disposed in-flight rejection still propagates original error');
    await disposeTestDesk(mounted);
  }

  // 11. Detached editor at settlement -> copied/detached, no mutation.
  {
    const mounted = await mountTestDesk();
    const { desk, host } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    desk.editor.setSelectedRange(rangeOfText(original, 'bravo'));
    const cutPromise = desk.cut();

    host.remove();
    await tick();
    check(desk.element.isConnected, false, 'eligibility: fixture editor detached');

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result, { status: 'copied', reason: 'detached' }, 'eligibility: disconnected editor reports copied/detached');
    check(textOf(desk), original, 'eligibility: detached editor is not modified');
    desk.dispose();
    await tick();
  }

  // 12. Mere selection/focus movement keeps eligibility and cuts the original range.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    const original = textOf(desk);
    const [a, b] = rangeOfText(original, 'bravo');
    desk.editor.setSelectedRange([a, b]);
    const cutPromise = desk.cut();

    desk.editor.setSelectedRange([19, 25]);
    const outside = document.createElement('input');
    outside.value = 'outside';
    document.body.appendChild(outside);
    outside.focus();
    outside.setSelectionRange(1, 4);
    await tick();

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'cut', 'eligibility: selection and focus moves do not invalidate');
    check(result.range, [a, b], 'eligibility: original range returned');
    check(textOf(desk), original.slice(0, a) + original.slice(b), 'eligibility: original range deleted');
    check(document.activeElement, outside, 'eligibility: outside focus preserved');
    check([outside.selectionStart, outside.selectionEnd], [1, 4], 'eligibility: outside input selection preserved');
    outside.remove();
    await disposeTestDesk(mounted);
  }

  // 13. Dispose and rebind while the old write is still pending: the old
  //     settlement must not mutate the editor or affect the new controller.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const oldPromise = desk.cut();
    const oldWrite = mounted.writes[0].d;
    check(desk.cutter.state(), 'writing', 'eligibility isolation: old controller writing');

    desk.cutter.dispose();
    const newWrite = deferred();
    let newCalls = 0;
    const replacement = createAsyncCut({
      element: desk.element,
      write: (payload) => {
        newCalls++;
        check(payload['text/plain'], 'bravo', 'eligibility isolation: new controller captures its own payload');
        return newWrite.promise;
      },
    });
    check(replacement.state(), 'idle', 'eligibility isolation: replacement controller idle');

    desk.editor.setSelectedRange(rangeOfText(textOf(desk), 'bravo'));
    const newPromise = replacement.cut();
    check(newCalls, 1, 'eligibility isolation: replacement issues its own write');
    check(replacement.state(), 'writing', 'eligibility isolation: replacement writing');

    oldWrite.resolve();
    const oldResult = await oldPromise;
    check(oldResult, { status: 'copied', reason: 'disposed' }, 'eligibility isolation: old promise settles copied/disposed');
    check(textOf(desk).includes('bravo'), true, 'eligibility isolation: old disposed settlement did not delete');
    check(replacement.state(), 'writing', 'eligibility isolation: replacement still pending after old settlement');

    newWrite.resolve();
    const newResult = await newPromise;
    check(newResult, { status: 'cut', range: [6, 11] }, 'eligibility isolation: replacement cuts normally');
    check(textOf(desk), 'Alpha  charlie\nSecond line\n', 'eligibility isolation: replacement performs the deletion');
    replacement.dispose();
    await disposeTestDesk(mounted);
  }
}

// ---------------------------------------------------------------------------
// TestHistorySelection: endpoint mapping, focus/DOM selection protection,
// single-step undo/redo with the right selections and redo preservation.
// ---------------------------------------------------------------------------

export async function TestHistorySelection(check) {
  // Trix Document.toString includes the block-break line feed of every block.
  const text = 'Alpha bravo charlie\nSecond line\n';
  const a = text.indexOf('bravo');
  const b = a + 'bravo'.length;
  check([a, b], [6, 11], 'history: fixture range matches documented positions');
  const deletedText = text.slice(0, a) + text.slice(b);
  check(deletedText, 'Alpha  charlie\nSecond line\n', 'history: expected deleted document');

  // 1. Endpoint mapping table for the current model selection.
  const mappingCases = [
    { current: [0, 5], expected: [0, 5], label: 'before range stays' },
    { current: [a, a], expected: [a, a], label: 'collapsed at a maps to a' },
    { current: [8, 9], expected: [a, a], label: 'inside range collapses to a' },
    { current: [b, b], expected: [a, a], label: 'at b maps to a' },
    { current: [a, b], expected: [a, a], label: 'original range collapses to a' },
    { current: [12, 19], expected: [7, 14], label: 'after range shifts by deletion length' },
    { current: [9, 20], expected: [a, 15], label: 'straddling range maps each endpoint' },
  ];

  for (const item of mappingCases) {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([a, b]);
    const cutPromise = desk.cut();
    // Move the CURRENT model selection after the trigger, before settlement.
    desk.editor.setSelectedRange(item.current);
    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'cut', 'history mapping [' + item.label + ']: cut succeeds');
    check(result.range, [a, b], 'history mapping [' + item.label + ']: deletes original range');
    check(Array.from(desk.editor.getSelectedRange()), item.expected, 'history mapping [' + item.label + ']: current selection mapped');
    check(textOf(desk), deletedText, 'history mapping [' + item.label + ']: document is the original range deletion');
    check(desk.editor.undoManager.undoEntries.length, 1, 'history mapping [' + item.label + ']: exactly one undo step');
    await disposeTestDesk(mounted);
  }

  // 2. Single independent undo/redo restores pre-commit current selection and mapped selection.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([a, b]);
    const cutPromise = desk.cut();
    desk.editor.setSelectedRange([19, 25]);
    mounted.writes[0].d.resolve();
    const cutResult = await cutPromise;
    check(cutResult, { status: 'cut', range: [a, b] }, 'history: cut result');
    check(textOf(desk), deletedText, 'history: post-cut document');
    check(Array.from(desk.editor.getSelectedRange()), [14, 20], 'history: post-cut mapped current selection');
    check(desk.editor.canUndo(), true, 'history: undo available');
    check(desk.editor.undoManager.undoEntries.length, 1, 'history: deletion is one independent undo entry');

    desk.editor.undo();
    check(textOf(desk), text, 'history: undo restores full body');
    check(Array.from(desk.editor.getSelectedRange()), [19, 25], 'history: undo restores the pre-commit current model selection');
    check(desk.editor.canRedo(), true, 'history: redo available after undo');
    check(desk.editor.undoManager.redoEntries.length, 1, 'history: one redo entry');

    desk.editor.redo();
    check(textOf(desk), deletedText, 'history: redo restores deletion result');
    check(Array.from(desk.editor.getSelectedRange()), [14, 20], 'history: redo restores mapped selection');
    await disposeTestDesk(mounted);
  }

  // 3. A copy-only settlement must not clear the existing redo branch; redo still works.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([a, b]);
    const cutPromise = desk.cut();
    desk.editor.setSelectedRange([19, 25]);
    mounted.writes[0].d.resolve();
    await cutPromise;
    desk.editor.undo(); // produce a redo branch from the successful cut
    check(desk.editor.canRedo(), true, 'history: redo branch established');

    // Now a pending cut that becomes copy-only because the body is edited.
    desk.editor.setSelectedRange([a, b]);
    const copiedPromise = desk.cut();
    desk.editor.insertString('note ');
    mounted.writes[1].d.resolve();
    const copied = await copiedPromise;
    check(copied, { status: 'copied', reason: 'edited' }, 'history: second cut is copy-only');
    check(desk.editor.canRedo(), true, 'history: copy-only cut preserves the prior redo branch');

    desk.editor.redo();
    check(textOf(desk), deletedText, 'history: redo after copy-only restores the earlier deletion');
    check(Array.from(desk.editor.getSelectedRange()), [14, 20], 'history: redo selection still mapped');
    await disposeTestDesk(mounted);
  }

  // 4. A rejected cut must not clear the redo branch.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([a, b]);
    const good = desk.cut();
    mounted.writes[0].d.resolve();
    await good;
    desk.editor.undo();
    check(desk.editor.canRedo(), true, 'history: redo branch for rejection case');

    desk.editor.setSelectedRange([a, b]);
    const bad = desk.cut();
    const denied = new Error('HistoryRejectDenied');
    mounted.writes[1].d.reject(denied);
    const error = await bad.then(
      () => null,
      (e) => e
    );
    check(error === denied, true, 'history: rejected cut propagates error');
    check(desk.editor.canRedo(), true, 'history: rejected cut preserves redo branch');
    desk.editor.redo();
    check(textOf(desk), deletedText, 'history: redo after rejection restores deletion');
    await disposeTestDesk(mounted);
  }

  // 5. Focus and DOM Selection in another control are preserved on commit.
  {
    const mounted = await mountTestDesk();
    const { desk } = mounted;
    desk.element.focus();
    desk.editor.setSelectedRange([a, b]);
    const cutPromise = desk.cut();

    const outside = document.createElement('div');
    outside.contentEditable = 'true';
    outside.textContent = 'outside selection text';
    outside.dataset.testOutside = '1';
    document.body.appendChild(outside);
    outside.focus();
    const outsideTextNode = outside.firstChild;
    const range = document.createRange();
    range.setStart(outsideTextNode, 3);
    range.setEnd(outsideTextNode, 13); // "side selec"
    const selection = document.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
    await tick();

    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'cut', 'history focus: cut succeeds with outside DOM selection');
    check(document.activeElement, outside, 'history focus: focus stays in the outside contenteditable');
    const liveSelection = document.getSelection();
    check(liveSelection.rangeCount > 0 && outside.contains(liveSelection.anchorNode), true, 'history focus: DOM Selection stays inside the outside control');
    check(liveSelection.toString(), 'side selec', 'history focus: outside selected text preserved');
    check(Array.from(desk.editor.getSelectedRange()), [a, a], 'history focus: editor model selection mapped to a');
    check(textOf(desk), deletedText, 'history focus: original range deleted');
    outside.remove();
    await disposeTestDesk(mounted);
  }

  // 6. Cross-block deletion is one undo step restoring the exact body and selection.
  {
    const html = '<div>Alpha <strong>bravo</strong> charlie</div><div>Second line</div>';
    const mounted = await mountTestDesk({ html });
    const { desk } = mounted;
    desk.element.focus();
    const body = textOf(desk);
    const start = body.indexOf('charlie');
    const end = body.indexOf('Second line') + 'Second line'.length;
    const triggerRange = [start, end];
    desk.editor.setSelectedRange(triggerRange);
    const cutPromise = desk.cut();
    // Move the current selection to a collapsed point after the trigger range.
    desk.editor.setSelectedRange([end + 2, end + 2]);
    mounted.writes[0].d.resolve();
    const result = await cutPromise;
    check(result.status, 'cut', 'history cross-block: cut succeeds');
    const cutBody = textOf(desk);
    check(cutBody !== body, true, 'history cross-block: body changed');
    check(desk.editor.undoManager.undoEntries.length, 1, 'history cross-block: single undo entry');

    desk.editor.undo();
    check(textOf(desk), body, 'history cross-block: undo restores exact cross-block body');
    const restoredSelection = Array.from(desk.editor.getSelectedRange());
    check(restoredSelection.length, 2, 'history cross-block: undo restores a model selection');
    check(desk.editor.canRedo(), true, 'history cross-block: redo available');
    desk.editor.redo();
    check(textOf(desk), cutBody, 'history cross-block: redo restores cut body');
    await disposeTestDesk(mounted);
  }
}
