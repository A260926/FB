// DeskDocs dispatch demonstration (Node, deterministic memory transport).
//
// Runs the real app/dispatcher.mjs coordinator and real app/window.mjs
// receivers over support/memory-network.mjs and plays three beats:
//   1. one request opens (it is first assigned to alpha-1, then the window
//      is closed and the coordinator hands it off to alpha-2 -> the single
//      counted `opened` result is the post-handoff open);
//   2. one request is cancelled while its slow load is in flight; the late
//      load resolution must never render (lateRenders === 0);
//   3. the close-window handoff is exactly beat 1, with the owner trail
//      recorded in `owners`.
//
// Writes out/window-demo.json for support/target.mjs.

import assert from 'node:assert/strict';
import {mkdirSync, writeFileSync} from 'node:fs';
import {createDispatcher} from '../app/dispatcher.mjs';
import {createWindow} from '../app/window.mjs';
import {createNetwork, deferred} from '../support/memory-network.mjs';

const net = createNetwork();
const hostBus = net.bus('host');
const dispatcher = createDispatcher({bus: hostBus});

// Every actual render is recorded so stale/late renders can be counted.
const renderLog = [];
// Assignment trail observed on the host bus (recipient + attempt).
const assignmentTrail = [];
hostBus.subscribe(message => {
  if (message && message.kind === 'assign') {
    assignmentTrail.push({requestId: message.requestId, owner: message.to, attempt: message.attempt});
  }
});

function makeWindow(id, workspace, load) {
  const bus = net.bus(`window-${id}`);
  const renders = [];
  const w = createWindow({
    bus,
    id,
    workspace,
    load,
    render(view) {
      renders.push(view);
      renderLog.push({window: id, requestId: view.requestId, doc: view.doc});
    },
    focus() {}
  });
  return {id, workspace, w, bus, renders};
}

// Gates keep the first recipients busy until the narrative beats release them.
const handoffGate = deferred(); // alpha-1's load for the handoff document
const cancelGate = deferred();  // alpha-2's slow load for the cancel document

const alpha1 = makeWindow('alpha-1', 'alpha', async doc => {
  if (doc === 'handoff') return handoffGate.promise;
  return {title: doc.toUpperCase(), text: 'document ' + doc};
});
const alpha2 = makeWindow('alpha-2', 'alpha', async doc => {
  if (doc === 'cancel-doc') return cancelGate.promise;
  return {title: doc.toUpperCase(), text: 'document ' + doc};
});
const alpha3 = makeWindow('alpha-3', 'alpha', async doc => ({title: doc.toUpperCase(), text: 'document ' + doc}));
const beta1 = makeWindow('beta-1', 'beta', async doc => ({title: doc.toUpperCase(), text: 'document ' + doc}));

try {
  await net.settle();
  await Promise.all([alpha1.w.ready(), alpha2.w.ready(), alpha3.w.ready(), beta1.w.ready()]);

  // -----------------------------------------------------------------------
  // Beat 1 + 3: one open that survives a window close -> handoff.
  // id order with no focus/doc advantage selects alpha-1 first.
  // -----------------------------------------------------------------------
  const openRequest = dispatcher.submit('demo-open', 'deskdoc://open/alpha/handoff?anchor=start');
  await net.settle();
  let openSnapshot = dispatcher.snapshot().requests.find(r => r.requestId === 'demo-open');
  assert.equal(openSnapshot.status, 'loading');
  assert.equal(openSnapshot.owner, 'alpha-1');
  assert.equal(openSnapshot.attempt, 1);

  // Close the assigned window before its slow load finishes.
  alpha1.w.dispose();
  await net.settle();

  const openResult = await openRequest;
  assert.deepEqual(openResult, {requestId: 'demo-open', status: 'opened', owner: 'alpha-2'});
  openSnapshot = dispatcher.snapshot().requests.find(r => r.requestId === 'demo-open');
  assert.deepEqual(openSnapshot, {requestId: 'demo-open', status: 'opened', owner: 'alpha-2', attempt: 2});
  assert.equal(alpha2.renders.length, 1);
  assert.equal(alpha2.renders[0].doc, 'handoff');
  assert.equal(alpha2.renders[0].anchor, 'start');
  assert.equal(alpha1.renders.length, 0);

  // The disposed window's load resolves late: it must not render.
  handoffGate.resolve({title: 'HANDOFF LATE', text: 'obsolete'});
  await net.settle();
  assert.equal(alpha1.renders.length, 0);

  const owners = assignmentTrail
    .filter(a => a.requestId === 'demo-open')
    .map(a => a.owner);
  assert.deepEqual(owners, ['alpha-1', 'alpha-2']);

  // -----------------------------------------------------------------------
  // Beat 2: one cancellation while loading; late load never renders.
  // After the handoff alpha-2 is free; id order picks it for cancel-doc and
  // its load is gated by cancelGate.
  // -----------------------------------------------------------------------
  const cancelRequest = dispatcher.submit('demo-cancel', 'deskdoc://open/alpha/cancel-doc?anchor=wait');
  await net.settle();
  const cancelSnapshot = dispatcher.snapshot().requests.find(r => r.requestId === 'demo-cancel');
  assert.equal(cancelSnapshot.status, 'loading');
  assert.equal(cancelSnapshot.owner, 'alpha-2');
  assert.equal(dispatcher.cancel('demo-cancel'), true);
  await net.settle();
  const cancelResult = await cancelRequest;
  assert.deepEqual(cancelResult, {requestId: 'demo-cancel', status: 'canceled'});
  assert.equal(dispatcher.cancel('demo-cancel'), false);

  cancelGate.resolve({title: 'CANCEL LATE', text: 'late payload'});
  await net.settle();
  // alpha-2 rendered only the legitimate handoff view; the canceled document
  // and the disposed alpha-1 session produced zero renders.
  assert.equal(alpha2.renders.length, 1);
  assert.equal(alpha2.renders[0].doc, 'handoff');

  // Workspace isolation: the beta window never receives alpha requests.
  assert.equal(beta1.renders.length, 0);

  const lateRenders = renderLog.filter(entry =>
    entry.requestId === 'demo-cancel' || entry.window === 'alpha-1'
  ).length;
  assert.equal(lateRenders, 0);

  const opened = dispatcher.snapshot().requests.filter(r => r.status === 'opened').length;
  const canceled = dispatcher.snapshot().requests.filter(r => r.status === 'canceled').length;
  assert.equal(opened, 1);
  assert.equal(canceled, 1);
  assert.ok(Array.isArray(owners) && owners.length > 0);

  const payload = {
    opened,
    canceled,
    lateRenders,
    owners,
    handoffAttempts: 2,
    assignmentTrail,
    renderLog,
    betaRenders: beta1.renders.length,
    requests: dispatcher.snapshot().requests
  };
  mkdirSync('out', {recursive: true});
  writeFileSync('out/window-demo.json', JSON.stringify(payload, null, 2));
  console.log(`DISPATCH-DEMO opened=${opened} canceled=${canceled} lateRenders=${lateRenders} owners=${JSON.stringify(owners)}`);
} finally {
  for (const win of [alpha1, alpha2, alpha3, beta1]) {
    try { win.w.dispose(); } catch {}
    try { win.bus.dispose(); } catch {}
  }
  try { dispatcher.dispose(); } catch {}
  try { hostBus.dispose(); } catch {}
}
