// DeskDocs dispatcher test suite.
//
// Contract: this module exports a non-empty `cases` array whose entries are
// exactly {name, run(check)}. support/run-regressions.mjs executes every
// case in an isolated child process and counts assertions made through the
// frozen check API (ok/equal/deepEqual/throws).
//
// Most cases drive the real app/dispatcher.mjs + app/window.mjs over the
// controllable support/memory-network.mjs transport. The `nativeTransport`
// case additionally runs the ORIGINAL vendor/sysend.js inside genuinely
// isolated node:worker_threads windows via support/sysend-context.mjs.

import {randomUUID} from 'node:crypto';
import {createNetwork, deferred} from '../support/memory-network.mjs';
import {createDispatcher} from '../app/dispatcher.mjs';
import {createWindow} from '../app/window.mjs';
import {startWindow, until} from '../support/worker-client.mjs';
import {parseDeepLink} from '../app/deeplink.mjs';

const ALPHA_INTRO = 'deskdoc://open/alpha/intro?anchor=start';

// ---------------------------------------------------------------------------
// In-memory scenario harness
// ---------------------------------------------------------------------------
function createHarness() {
  const net = createNetwork();
  const hostBus = net.bus('host');
  const dispatcher = createDispatcher({bus: hostBus});
  const entries = [];
  const wire = [];
  hostBus.subscribe(message => {
    if (message && typeof message === 'object') {
      wire.push({kind: message.kind, to: message.to, from: message.from, requestId: message.requestId, attempt: message.attempt, token: message.token});
    }
  });
  let endpointSeq = 0;

  function addWindow(id, workspace, options = {}) {
    const bus = net.bus('endpoint-' + (++endpointSeq));
    const loads = [];
    const renders = [];
    const focuses = [];
    const userLoad = options.load || (async doc => ({title: doc.toUpperCase(), text: 'body-' + doc}));
    const load = async (doc, loadOptions) => {
      loads.push({doc, aborted: !!(loadOptions && loadOptions.signal && loadOptions.signal.aborted)});
      return userLoad(doc, loadOptions);
    };
    const render = options.render || (view => { renders.push(view); });
    const focus = options.focus || (info => { focuses.push(info); });
    const w = createWindow({bus, id, workspace, load, render, focus});
    const entry = {id, workspace, w, bus, loads, renders, focuses};
    entries.push(entry);
    return entry;
  }

  async function boot(...list) {
    const targets = list.length ? list : entries;
    await net.settle();
    await Promise.all(targets.map(e => e.w.ready()));
  }

  function requestOf(requestId) {
    return dispatcher.snapshot().requests.find(r => r.requestId === requestId);
  }

  function windowOf(id) {
    return dispatcher.snapshot().windows.find(w => w.id === id);
  }

  async function disposeAll() {
    for (const e of entries) {
      try { e.w.dispose(); } catch {}
    }
    try { dispatcher.dispose(); } catch {}
    for (const e of entries) {
      try { e.bus.dispose(); } catch {}
    }
    try { hostBus.dispose(); } catch {}
  }

  return {net, hostBus, dispatcher, wire, entries, addWindow, boot, requestOf, windowOf, disposeAll, deferred};
}

function wireEvents(wire, requestId, kind) {
  return wire.filter(e => e.requestId === requestId && (!kind || e.kind === kind));
}

// ---------------------------------------------------------------------------
// Case 1: recipient priority, id tie-break, workspace isolation, doc reuse
// ---------------------------------------------------------------------------
async function recipientChoice(check) {
  const h = createHarness();
  try {
    const a = h.addWindow('a', 'alpha');
    const b = h.addWindow('b', 'alpha');
    const z = h.addWindow('z', 'beta');
    await h.boot();

    // No open document and no focused window -> id string ascending.
    const r1 = h.dispatcher.submit('rc-1', 'deskdoc://open/alpha/intro?anchor=first');
    await h.net.settle();
    check.deepEqual(await r1, {requestId: 'rc-1', status: 'opened', owner: 'a'});
    check.equal(a.renders.length, 1);
    check.equal(b.renders.length, 0);
    check.equal(z.renders.length, 0);
    check.deepEqual(a.focuses[0], {anchor: 'first'});
    check.equal(a.loads.length, 1);
    check.deepEqual(h.requestOf('rc-1'), {requestId: 'rc-1', status: 'opened', owner: 'a', attempt: 1});

    // Focus priority outranks id order.
    b.w.setFocused(true);
    await h.net.settle();
    const r2 = h.dispatcher.submit('rc-2', 'deskdoc://open/alpha/api?anchor=ref');
    await h.net.settle();
    check.deepEqual(await r2, {requestId: 'rc-2', status: 'opened', owner: 'b'});
    check.equal(b.renders.length, 1);
    check.equal(b.renders[0].doc, 'api');
    check.deepEqual(b.focuses[0], {anchor: 'ref'});
    check.equal(a.renders.length, 1);

    // Already-open target document has the highest priority, even when another
    // window is focused. Re-selecting intro on `a` reuses current/DOM and only
    // moves anchor/requestId + focus: no second load or render.
    const currentBefore = a.w.snapshot().current;
    check.equal(currentBefore.doc, 'intro');
    b.w.setFocused(false);
    a.w.setFocused(true);
    await h.net.settle();
    const r3 = h.dispatcher.submit('rc-3', 'deskdoc://open/alpha/intro?anchor=again');
    await h.net.settle();
    check.deepEqual(await r3, {requestId: 'rc-3', status: 'opened', owner: 'a'});
    check.ok(a.w.snapshot().current === currentBefore, 'current object must be preserved on reuse');
    check.equal(a.loads.length, 1, 'reused document must not reload');
    check.equal(a.renders.length, 1, 'reused document must not re-render');
    check.ok(a.renders[0] === currentBefore, 'the single render received the preserved current object');
    check.equal(currentBefore.anchor, 'again', 'anchor moves on the preserved object');
    check.equal(a.w.snapshot().current.requestId, 'rc-3');
    check.equal(a.focuses.length, 2);
    check.deepEqual(a.focuses[1], {anchor: 'again'});
    check.equal(h.requestOf('rc-3').attempt, 1);

    // Without doc/focus advantage the id tie-break still applies to new docs.
    a.w.setFocused(false);
    await h.net.settle();
    const r4 = h.dispatcher.submit('rc-4', 'deskdoc://open/alpha/usage');
    await h.net.settle();
    check.equal((await r4).owner, 'a');

    // Beta links never leave the beta workspace.
    const r5 = h.dispatcher.submit('rc-5', 'deskdoc://open/beta/usage?anchor=beta');
    await h.net.settle();
    check.deepEqual(await r5, {requestId: 'rc-5', status: 'opened', owner: 'z'});
    check.equal(z.renders.length, 1);
    check.equal(z.renders[0].anchor, 'beta');
    check.equal(b.renders.length, 1); // api only (rc-2)
    check.equal(a.renders.length, 2); // intro (rc-1) + usage (rc-4); intro reuse rc-3 added none

    // Snapshot registry carries the reported focus/current state.
    check.equal(h.windowOf('b').focused, false);
    check.equal(h.windowOf('a').currentDoc, 'usage');
    check.equal(h.windowOf('z').workspace, 'beta');
  } finally {
    await h.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 2: duplicate requests through both entry points + id/link conflict
// ---------------------------------------------------------------------------
async function duplicateEntries(check) {
  const h = createHarness();
  try {
    const a = h.addWindow('a', 'alpha');
    const b = h.addWindow('b', 'alpha');
    await h.boot();

    // Window-entry submit (a forwards over the wire) is the first request.
    const viaWindow = a.w.submit('dup-1', ALPHA_INTRO);
    await h.net.settle();
    const first = await viaWindow;
    check.deepEqual(first, {requestId: 'dup-1', status: 'opened', owner: 'a'});
    check.equal(a.loads.length, 1);
    check.equal(a.renders.length, 1);

    // Same id + same parsed link through the HOST entry merges to the result.
    const viaHost = h.dispatcher.submit('dup-1', ALPHA_INTRO);
    await h.net.settle();
    check.deepEqual(await viaHost, first);
    check.equal(a.loads.length, 1, 'duplicate must not load again');
    check.equal(a.renders.length, 1, 'duplicate must not focus/render again');

    // Same id + same link through a second WINDOW entry also merges and the
    // result is delivered back to that caller.
    const viaOtherWindow = b.w.submit('dup-1', ALPHA_INTRO);
    await h.net.settle();
    check.deepEqual(await viaOtherWindow, first);
    check.equal(b.renders.length, 0, 'merged duplicate must not assign b');

    // Same id with a different link on the host entry rejects; the original
    // request and its result remain unchanged.
    let hostConflict = null;
    try {
      await h.dispatcher.submit('dup-1', 'deskdoc://open/alpha/api');
    } catch (error) { hostConflict = error; }
    check.ok(hostConflict instanceof Error, 'conflicting host submit must reject');
    check.ok(/different link/.test(hostConflict.message));
    check.deepEqual(h.requestOf('dup-1'), {requestId: 'dup-1', status: 'opened', owner: 'a', attempt: 1});

    // Same id with a different link through a window entry rejects too; pump
    // the wire round trip while holding the rejection handler.
    let windowConflict = null;
    const windowConflictPromise = a.w.submit('dup-1', 'deskdoc://open/alpha/api');
    windowConflictPromise.catch(error => { windowConflict = error; });
    await h.net.settle();
    check.ok(windowConflict instanceof Error, 'conflicting window submit must reject');
    check.ok(/different link/.test(windowConflict.message));
    check.equal(a.renders.length, 1);

    // Malformed links are rejected by the parser used by both entries.
    check.throws(() => parseDeepLink('https://open/alpha/intro'), /Invalid deep link/);
    check.throws(() => parseDeepLink('deskdoc://open/alpha'), /Expected workspace\/document/);
    let badLink = null;
    try { await h.dispatcher.submit('dup-bad', 'not a link'); } catch (e) { badLink = e; }
    check.ok(badLink instanceof Error);

    // Constructors validate their dependencies.
    check.throws(() => createDispatcher({}), /bus/);
    check.throws(() => createWindow({bus: h.hostBus, id: 'x', workspace: 'alpha'}), /load/);
  } finally {
    await h.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 3: no-window waiting, busy windows and FIFO receipt order
// ---------------------------------------------------------------------------
async function queueAndBusy(check) {
  // No window exists when the request arrives: it waits queued with owner null.
  const h = createHarness();
  try {
    const waiting = h.dispatcher.submit('q-no-window', 'deskdoc://open/alpha/usage');
    await h.net.settle();
    check.deepEqual(h.requestOf('q-no-window'), {requestId: 'q-no-window', status: 'queued', owner: null, attempt: 0});

    const w = h.addWindow('w', 'alpha');
    await h.boot();
    await h.net.settle();
    check.deepEqual(await waiting, {requestId: 'q-no-window', status: 'opened', owner: 'w'});
    check.equal(w.renders.length, 1);
    check.equal(h.requestOf('q-no-window').attempt, 1);
  } finally {
    await h.disposeAll();
  }

  // One slow window: the first request occupies it; later requests queue in
  // host receipt order and drain as the load gate releases.
  const h2 = createHarness();
  try {
    const gate1 = deferred();
    const gate2 = deferred();
    const a = h2.addWindow('a', 'alpha', {
      load: async doc => {
        if (doc === 'intro') return gate1.promise;
        if (doc === 'api') return gate2.promise;
        return {title: doc.toUpperCase(), text: doc};
      }
    });
    await h2.boot();

    const q1 = h2.dispatcher.submit('q-1', 'deskdoc://open/alpha/intro');
    await h2.net.settle();
    check.equal(h2.requestOf('q-1').status, 'loading');
    check.equal(h2.requestOf('q-1').owner, 'a');
    check.equal(h2.requestOf('q-1').attempt, 1);

    const q2 = h2.dispatcher.submit('q-2', 'deskdoc://open/alpha/api');
    const q3 = h2.dispatcher.submit('q-3', 'deskdoc://open/alpha/usage');
    await h2.net.settle();
    check.deepEqual(h2.requestOf('q-2'), {requestId: 'q-2', status: 'queued', owner: null, attempt: 0});
    check.deepEqual(h2.requestOf('q-3'), {requestId: 'q-3', status: 'queued', owner: null, attempt: 0});
    check.equal(a.renders.length, 0);

    // Record dispatch order from the host's own assign messages.
    const assigns = h2.wire.filter(e => e.kind === 'assign').map(e => `${e.requestId}->${e.to}#${e.attempt}`);
    check.deepEqual(assigns, ['q-1->a#1']);

    gate1.resolve({title: 'INTRO', text: 'first'});
    await h2.net.settle();
    // q-1 completes, q-2 (earliest queued) takes the window and blocks on gate2.
    check.deepEqual(await q1, {requestId: 'q-1', status: 'opened', owner: 'a'});
    check.equal(a.renders.length, 1);
    check.equal(h2.requestOf('q-2').status, 'loading');
    check.equal(h2.requestOf('q-2').attempt, 1);
    check.equal(h2.requestOf('q-3').status, 'queued');

    gate2.resolve({title: 'API', text: 'second'});
    await h2.net.settle();
    check.deepEqual(await q2, {requestId: 'q-2', status: 'opened', owner: 'a'});
    check.deepEqual(await q3, {requestId: 'q-3', status: 'opened', owner: 'a'});
    check.equal(a.renders.length, 3);
    const finalAssigns = h2.wire.filter(e => e.kind === 'assign').map(e => `${e.requestId}->${e.to}#${e.attempt}`);
    check.deepEqual(finalAssigns, ['q-1->a#1', 'q-2->a#1', 'q-3->a#1']);
  } finally {
    await h2.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 4: cancellation boundary (queued / loading / after publish) + signals
// ---------------------------------------------------------------------------
async function cancellationBoundary(check) {
  // Cancel before registration messages are pumped: the request is queued with
  // no known window and cancel settles it immediately.
  const h0 = createHarness();
  try {
    const a0 = h0.addWindow('a', 'alpha'); // register is queued, not pumped yet
    const early = h0.dispatcher.submit('cb-early', ALPHA_INTRO);
    check.equal(h0.dispatcher.cancel('cb-early'), true);
    await h0.net.settle();
    check.deepEqual(await early, {requestId: 'cb-early', status: 'canceled'});
    check.equal(h0.requestOf('cb-early').status, 'canceled');
    check.equal(h0.dispatcher.cancel('cb-early'), false);
    await a0.w.ready();
    check.equal(a0.renders.length, 0);
  } finally {
    await h0.disposeAll();
  }

  // Cancel while the assigned window's load is pending: true + canceled result,
  // AbortSignal fires, a load that resolves late never renders.
  const h1 = createHarness();
  try {
    const gate = deferred();
    let capturedSignal = null;
    const a = h1.addWindow('a', 'alpha', {
      load: async (doc, {signal}) => {
        capturedSignal = signal;
        return gate.promise; // deliberately ignores the signal
      }
    });
    await h1.boot();

    const canceled = h1.dispatcher.submit('cb-load', 'deskdoc://open/alpha/api?anchor=x');
    await h1.net.settle();
    check.equal(h1.requestOf('cb-load').status, 'loading');
    check.equal(h1.dispatcher.cancel('cb-load'), true);
    await h1.net.settle();
    check.deepEqual(await canceled, {requestId: 'cb-load', status: 'canceled'});
    check.ok(capturedSignal && capturedSignal.aborted, 'cancel must abort the load signal');
    check.equal(h1.dispatcher.cancel('cb-load'), false);

    gate.resolve({title: 'LATE API', text: 'after cancel'});
    await h1.net.settle();
    check.equal(a.renders.length, 0);
    check.equal(a.w.snapshot().current, null);
    const publishedForCanceled = wireEvents(h1.wire, 'cb-load', 'published');
    check.equal(publishedForCanceled.length, 0);
  } finally {
    await h1.disposeAll();
  }

  // Once publish permission has been sent (status 'publishing'), cancel returns
  // false and the publication still completes as opened.
  const h2 = createHarness();
  try {
    h2.net.hold(item => item.message && item.message.kind === 'publish');
    const a = h2.addWindow('a', 'alpha');
    await h2.boot();

    const opening = h2.dispatcher.submit('cb-publish', ALPHA_INTRO);
    await h2.net.settle();
    check.equal(h2.requestOf('cb-publish').status, 'publishing', 'publish permission is in flight');
    check.equal(h2.dispatcher.cancel('cb-publish'), false);

    h2.net.release();
    await h2.net.settle();
    check.deepEqual(await opening, {requestId: 'cb-publish', status: 'opened', owner: 'a'});
    check.equal(a.renders.length, 1);
    check.equal(a.focuses.length, 1);
    check.equal(h2.dispatcher.cancel('cb-publish'), false);
  } finally {
    h2.net.release();
    await h2.disposeAll();
  }

  // Cancel of an unknown / already settled id is false.
  const h3 = createHarness();
  try {
    check.equal(h3.dispatcher.cancel('does-not-exist'), false);
    const a = h3.addWindow('a', 'alpha');
    await h3.boot();
    const done = h3.dispatcher.submit('cb-done', ALPHA_INTRO);
    await h3.net.settle();
    await done;
    check.equal(h3.dispatcher.cancel('cb-done'), false);
  } finally {
    await h3.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 5: unload handoff, workspace switch, same-id remount, load failure
// ---------------------------------------------------------------------------
async function windowHandoff(check) {
  // (a) Dispose the assigned slow window -> host releases and re-dispatches to
  // b with attempt increment; the stale late load renders nothing.
  const h = createHarness();
  try {
    const gateA = deferred();
    const a = h.addWindow('a', 'alpha', {
      load: async doc => (doc === 'usage' ? gateA.promise : {title: doc.toUpperCase(), text: doc})
    });
    const b = h.addWindow('b', 'alpha');
    await h.boot();

    const handoff = h.dispatcher.submit('wh-unload', 'deskdoc://open/alpha/usage?anchor=go');
    await h.net.settle();
    check.deepEqual(h.requestOf('wh-unload'), {requestId: 'wh-unload', status: 'loading', owner: 'a', attempt: 1});

    a.w.dispose();
    await h.net.settle();
    check.deepEqual(await handoff, {requestId: 'wh-unload', status: 'opened', owner: 'b'});
    check.deepEqual(h.requestOf('wh-unload'), {requestId: 'wh-unload', status: 'opened', owner: 'b', attempt: 2});
    check.equal(b.renders.length, 1);
    check.equal(b.renders[0].anchor, 'go');
    check.equal(a.renders.length, 0);

    gateA.resolve({title: 'OBSOLETE', text: 'late'});
    await h.net.settle();
    check.equal(a.renders.length, 0);
    check.equal(b.w.snapshot().current.doc, 'usage');
    const assigns = h.wire.filter(e => e.kind === 'assign' && e.requestId === 'wh-unload').map(e => `${e.to}#${e.attempt}`);
    check.deepEqual(assigns, ['a#1', 'b#2']);
  } finally {
    await h.disposeAll();
  }

  // (b) Workspace switch clears the old view, invalidates the old assignment
  // and re-registers; the old workspace request waits for a new alpha window,
  // while the switched window serves its new workspace.
  const h2 = createHarness();
  try {
    const moveGate = deferred();
    const sw = h2.addWindow('sw', 'alpha', {
      load: async doc => (doc === 'move-doc' ? moveGate.promise : {title: doc.toUpperCase(), text: doc})
    });
    await h2.boot();

    const moved = h2.dispatcher.submit('wh-switch', 'deskdoc://open/alpha/move-doc');
    await h2.net.settle();
    check.equal(h2.requestOf('wh-switch').owner, 'sw');

    sw.w.setWorkspace('beta');
    await h2.net.settle();
    check.equal(sw.w.snapshot().workspace, 'beta');
    check.equal(sw.w.snapshot().current, null, 'switch clears the old view immediately');
    check.deepEqual(h2.requestOf('wh-switch'), {requestId: 'wh-switch', status: 'queued', owner: null, attempt: 1});
    check.equal(h2.windowOf('sw').workspace, 'beta');

    const alpha2 = h2.addWindow('alpha-2', 'alpha');
    await h2.boot();
    await h2.net.settle();
    check.deepEqual(await moved, {requestId: 'wh-switch', status: 'opened', owner: 'alpha-2'});
    check.equal(h2.requestOf('wh-switch').attempt, 2);

    const betaJob = h2.dispatcher.submit('wh-beta', 'deskdoc://open/beta/intro?anchor=b');
    await h2.net.settle();
    check.deepEqual(await betaJob, {requestId: 'wh-beta', status: 'opened', owner: 'sw'});
    check.equal(sw.renders.length, 1);
    check.equal(sw.renders[0].doc, 'intro');
    check.deepEqual(sw.focuses[0], {anchor: 'b'});

    moveGate.resolve({title: 'LATE MOVE', text: 'obsolete'});
    await h2.net.settle();
    check.equal(sw.renders.length, 1, 'stale alpha load must not render after switch');
  } finally {
    await h2.disposeAll();
  }

  // (c) Same application id remounted as a fresh window instance takes over
  // the pending request; the old session's late load never renders.
  const h3 = createHarness();
  try {
    const oldGate = deferred();
    const oldBus = h3.net.bus('remount-old-endpoint');
    const oldRenders = [];
    const oldW = createWindow({
      bus: oldBus, id: 'dup', workspace: 'alpha',
      load: async doc => (doc === 'remount-doc' ? oldGate.promise : {title: doc, text: doc}),
      render: v => oldRenders.push(v), focus: () => {}
    });
    await h3.net.settle();
    await oldW.ready();

    const remount = h3.dispatcher.submit('wh-remount', 'deskdoc://open/alpha/remount-doc');
    await h3.net.settle();
    check.equal(h3.requestOf('wh-remount').owner, 'dup');
    const oldAssign = h3.wire.find(e => e.kind === 'assign' && e.requestId === 'wh-remount');
    check.equal(oldAssign.attempt, 1);

    // Old window goes away (cooperative dispose + leave).
    oldW.dispose();
    await h3.net.settle();
    check.equal(h3.requestOf('wh-remount').status, 'queued');

    // New window instance reuses the same id on a fresh transport endpoint.
    const newBus = h3.net.bus('remount-new-endpoint');
    const newRenders = [];
    const newW = createWindow({
      bus: newBus, id: 'dup', workspace: 'alpha',
      load: async doc => ({title: doc.toUpperCase(), text: 'fresh-' + doc}),
      render: v => newRenders.push(v), focus: () => {}
    });
    await h3.net.settle();
    await newW.ready();
    await h3.net.settle();

    check.deepEqual(await remount, {requestId: 'wh-remount', status: 'opened', owner: 'dup'});
    check.equal(h3.requestOf('wh-remount').attempt, 2);
    check.equal(newRenders.length, 1);
    check.equal(newRenders[0].text, 'fresh-remount-doc');

    oldGate.resolve({title: 'OLD SESSION', text: 'late'});
    await h3.net.settle();
    check.equal(oldRenders.length, 0);

    newW.dispose();
    newBus.dispose();
    oldBus.dispose();
  } finally {
    await h3.dispatcher.dispose();
    h3.hostBus.dispose();
  }

  // (d) Load failure excludes that window for the request and tries the next
  // candidate; when every matching window has failed, the request fails.
  const h4 = createHarness();
  try {
    const f1 = h4.addWindow('f1', 'alpha', {
      load: async doc => { if (doc === 'fail-doc') throw new Error('disk gone'); return {title: doc, text: doc}; }
    });
    const f2 = h4.addWindow('f2', 'alpha', {
      load: async doc => { if (doc === 'fail-doc') throw new Error('disk gone too'); return {title: doc, text: doc}; }
    });
    await h4.boot();

    const failed = h4.dispatcher.submit('wh-fail', 'deskdoc://open/alpha/fail-doc');
    await h4.net.settle();
    check.deepEqual(await failed, {requestId: 'wh-fail', status: 'failed'});
    check.deepEqual(h4.requestOf('wh-fail'), {requestId: 'wh-fail', status: 'failed', owner: null, attempt: 2});
    check.equal(f1.loads.filter(l => l.doc === 'fail-doc').length, 1);
    check.equal(f2.loads.filter(l => l.doc === 'fail-doc').length, 1);
    check.equal(f1.renders.length, 0);
    check.equal(f2.renders.length, 0);

    // Failure exclusion is per-request: another document still selects f1.
    const ok = h4.dispatcher.submit('wh-ok', 'deskdoc://open/alpha/intro');
    await h4.net.settle();
    check.deepEqual(await ok, {requestId: 'wh-ok', status: 'opened', owner: 'f1'});
    check.equal(f1.renders.length, 1);
  } finally {
    await h4.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 6: stale ready/publish/ack and late promises cannot resurrect tasks
// ---------------------------------------------------------------------------
async function staleMessages(check) {
  // (A) Canceled request: late `loaded`/`published` from the old token and a
  // late publish permission aimed at the window must all be ignored.
  const h = createHarness();
  try {
    const gate = deferred();
    const a = h.addWindow('a', 'alpha', {load: async () => gate.promise});
    await h.boot();

    const canceled = h.dispatcher.submit('stale-cancel', ALPHA_INTRO);
    await h.net.settle();
    const assign = h.wire.find(e => e.kind === 'assign' && e.requestId === 'stale-cancel');
    check.equal(assign.to, 'a');
    check.equal(assign.attempt, 1);
    check.equal(h.dispatcher.cancel('stale-cancel'), true);
    await h.net.settle();
    check.deepEqual(await canceled, {requestId: 'stale-cancel', status: 'canceled'});

    // Late ready and publication confirmation carrying the dead token.
    a.bus.send({kind: 'loaded', from: 'a', to: 'host', requestId: 'stale-cancel', attempt: 1, token: assign.token});
    a.bus.send({kind: 'published', from: 'a', to: 'host', requestId: 'stale-cancel', attempt: 1, token: assign.token, doc: 'intro'});
    // Late publish permission delivered straight to the window session.
    a.bus.send({kind: 'publish', from: 'host', to: 'a', requestId: 'stale-cancel', attempt: 1, token: assign.token});
    await h.net.settle();
    check.equal(h.requestOf('stale-cancel').status, 'canceled');
    check.equal(a.renders.length, 0);
    check.equal(a.w.snapshot().current, null);
    gate.resolve({title: 'LATE', text: 'x'});
    await h.net.settle();
    check.equal(a.renders.length, 0);
  } finally {
    await h.disposeAll();
  }

  // (B) Re-dispatched request: the old slow window is disposed and the request
  // completes on the backup with attempt 2. The old session's late ready /
  // confirm and its late load Promise cannot change the outcome.
  const h2 = createHarness();
  try {
    const oldGate = deferred();
    const slow = h2.addWindow('aa-slow', 'alpha', {load: async () => oldGate.promise});
    const fast = h2.addWindow('bb-fast', 'alpha');
    await h2.boot();

    const handoff = h2.dispatcher.submit('stale-red', 'deskdoc://open/alpha/usage?anchor=late');
    await h2.net.settle();
    const oldAssign = h2.wire.find(e => e.kind === 'assign' && e.requestId === 'stale-red');
    check.equal(oldAssign.to, 'aa-slow');
    check.equal(oldAssign.attempt, 1);

    slow.w.dispose();
    await h2.net.settle();
    check.deepEqual(await handoff, {requestId: 'stale-red', status: 'opened', owner: 'bb-fast'});
    check.deepEqual(h2.requestOf('stale-red'), {requestId: 'stale-red', status: 'opened', owner: 'bb-fast', attempt: 2});
    check.equal(fast.renders.length, 1);
    check.equal(fast.renders[0].anchor, 'late');

    // Stale messages from the dead attempt-1 session.
    slow.bus.send({kind: 'loaded', from: 'aa-slow', to: 'host', requestId: 'stale-red', attempt: 1, token: oldAssign.token});
    slow.bus.send({kind: 'published', from: 'aa-slow', to: 'host', requestId: 'stale-red', attempt: 1, token: oldAssign.token, doc: 'usage'});
    await h2.net.settle();
    check.equal(h2.requestOf('stale-red').owner, 'bb-fast');
    check.equal(h2.requestOf('stale-red').attempt, 2);
    check.equal(fast.renders.length, 1);

    // The old load finally resolves: its disposed window never renders.
    oldGate.resolve({title: 'OLD USAGE', text: 'obsolete'});
    await h2.net.settle();
    check.equal(slow.renders.length, 0);
  } finally {
    await h2.disposeAll();
  }
}

// ---------------------------------------------------------------------------
// Case 7 (required group): REAL sysend + isolated worker_threads windows
// ---------------------------------------------------------------------------
async function nativeTransport(check) {
  const channel = 'dispatch-test-' + randomUUID();
  const entry = new URL('../support/target-worker.mjs', import.meta.url);
  const workers = [];
  let host;
  try {
    host = await startWindow({channel, role: 'host'}, entry);
    workers.push(host);
    const a = await startWindow({channel, role: 'client', id: 'nt-a', workspace: 'alpha'}, entry);
    const b = await startWindow({channel, role: 'client', id: 'nt-b', workspace: 'alpha'}, entry);
    const beta = await startWindow({channel, role: 'client', id: 'nt-z', workspace: 'beta'}, entry);
    workers.push(a, b, beta);

    // Real BroadcastChannel delivery through the original vendored sysend:
    // equal priority (no docs, no focus) -> id ascending nt-a.
    const result = await a.ask('submit', {requestId: 'nt-1', link: 'deskdoc://open/alpha/intro?anchor=native'});
    check.equal(result.status, 'opened');
    check.equal(result.owner, 'nt-a');

    const sa = await until(() => a.ask('snapshot'), s => s.renders === 1, 5000);
    const sb = await b.ask('snapshot');
    const sz = await beta.ask('snapshot');
    check.equal(sa.current.doc, 'intro');
    check.equal(sa.current.anchor, 'native');
    check.equal(sa.current.requestId, 'nt-1');
    check.equal(typeof sa.current.title === 'string' && sa.current.title.length > 0, true);
    check.equal(sa.focuses, 1);
    check.equal(sb.renders, 0);
    check.equal(sz.renders, 0);

    // Duplicate id+link via the host worker entry returns the same result and
    // does not load/render again in nt-a.
    const duplicate = await host.ask('submit', {requestId: 'nt-1', link: 'deskdoc://open/alpha/intro?anchor=native'});
    check.deepEqual(duplicate, result);
    check.equal((await a.ask('snapshot')).renders, 1);
    check.equal((await b.ask('snapshot')).renders, 0);

    // Focus priority over id order, with a poll so the focus wire message has
    // reached the host before the next submission.
    await b.ask('focused', {value: true});
    await until(() => host.ask('snapshot'), s => {
      const w = s.windows && s.windows.find(x => x.id === 'nt-b');
      return w && w.focused === true;
    }, 5000);
    const r2 = await host.ask('submit', {requestId: 'nt-2', link: 'deskdoc://open/alpha/api?anchor=ref'});
    check.equal(r2.status, 'opened');
    check.equal(r2.owner, 'nt-b');
    const sb2 = await until(() => b.ask('snapshot'), s => s.renders === 1, 5000);
    check.equal(sb2.current.doc, 'api');
    check.equal(sb2.current.anchor, 'ref');
    check.equal(sb2.focuses, 1);
    check.equal((await a.ask('snapshot')).renders, 1);

    // Beta workspace isolation over the native channel.
    const r3 = await host.ask('submit', {requestId: 'nt-3', link: 'deskdoc://open/beta/usage?anchor=z'});
    check.equal(r3.owner, 'nt-z');
    const sz2 = await until(() => beta.ask('snapshot'), s => s.renders === 1, 5000);
    check.equal(sz2.current.doc, 'usage');
    check.equal(sz2.current.anchor, 'z');
    check.equal((await a.ask('snapshot')).renders, 1);
    check.equal((await b.ask('snapshot')).renders, 1);

    // Host snapshot over IPC exposes the exact request shape.
    const hs = await host.ask('snapshot');
    const nt1 = hs.requests.find(r => r.requestId === 'nt-1');
    check.deepEqual(nt1, {requestId: 'nt-1', status: 'opened', owner: 'nt-a', attempt: 1});
    const nt2 = hs.requests.find(r => r.requestId === 'nt-2');
    check.deepEqual(nt2, {requestId: 'nt-2', status: 'opened', owner: 'nt-b', attempt: 1});

    // A window-entry submit from nt-b for a fresh request is coordinated by
    // the host and the final result returns through the worker IPC boundary.
    const r4 = await b.ask('submit', {requestId: 'nt-4', link: 'deskdoc://open/alpha/usage?anchor=via-b'});
    // nt-b is focused and already has api open; usage is a new doc, so focus
    // priority selects nt-b itself.
    check.equal(r4.status, 'opened');
    check.equal(r4.owner, 'nt-b');
    const sb4 = await until(() => b.ask('snapshot'), s => s.renders === 2, 5000);
    check.equal(sb4.current.doc, 'usage');
  } finally {
    await Promise.all(workers.map(w => w.close().catch(() => {})));
  }
}

// ---------------------------------------------------------------------------
// Case 8: coordinator dispose rejects unfinished promises and stops listening
// ---------------------------------------------------------------------------
async function dispatcherDispose(check) {
  const h = createHarness();
  try {
    const gate = deferred();
    h.addWindow('a', 'alpha', {load: async () => gate.promise});
    await h.boot();
    const pending = h.dispatcher.submit('dd-1', ALPHA_INTRO);
    await h.net.settle();
    check.equal(h.requestOf('dd-1').status, 'loading');
    h.dispatcher.dispose();
    let error = null;
    try { await pending; } catch (e) { error = e; }
    check.ok(error instanceof Error);
    check.ok(/disposed/.test(error.message));
    // Dispose is idempotent and cancel after dispose is false.
    h.dispatcher.dispose();
    check.equal(h.dispatcher.cancel('dd-1'), false);
    gate.resolve({title: 'late', text: 'x'});
    await h.net.settle();
  } finally {
    for (const e of h.entries) { try { e.w.dispose(); } catch {} }
    for (const e of h.entries) { try { e.bus.dispose(); } catch {} }
    try { h.hostBus.dispose(); } catch {}
  }
}

export const cases = [
  {name: 'recipientChoice', run: recipientChoice},
  {name: 'duplicateEntries', run: duplicateEntries},
  {name: 'queueAndBusy', run: queueAndBusy},
  {name: 'cancellationBoundary', run: cancellationBoundary},
  {name: 'windowHandoff', run: windowHandoff},
  {name: 'staleMessages', run: staleMessages},
  {name: 'nativeTransport', run: nativeTransport},
  {name: 'dispatcherDispose', run: dispatcherDispose}
];
