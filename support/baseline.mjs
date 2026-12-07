// Baseline cross-window production path: real node:worker_threads + the
// original vendored sysend.js over native BroadcastChannel. Every worker has
// its own JS context and its own app/dispatcher.mjs or app/window.mjs
// instance; no in-memory bus is used. This records the coordinated path after
// the dispatcher introduction (the earlier broadcast-every-window behaviour
// is replaced by host-selected single recipients).
import assert from 'node:assert/strict';
import {randomUUID} from 'node:crypto';
import {startWindow, until} from './worker-client.mjs';
import {parseDeepLink} from '../app/deeplink.mjs';

assert.deepEqual(parseDeepLink('deskdoc://open/alpha/intro?anchor=first'), {workspace: 'alpha', doc: 'intro', anchor: 'first'});
assert.throws(() => parseDeepLink('https://open/alpha/intro'));

const channel = randomUUID();
const entry = new URL('./target-worker.mjs', import.meta.url);
const workers = [];
try {
  const host = await startWindow({channel, role: 'host'}, entry);
  workers.push(host);
  const a = await startWindow({channel, role: 'client', id: 'a', workspace: 'alpha'}, entry);
  workers.push(a);
  const a2 = await startWindow({channel, role: 'client', id: 'a2', workspace: 'alpha'}, entry);
  workers.push(a2);
  const b = await startWindow({channel, role: 'client', id: 'b', workspace: 'beta'}, entry);
  workers.push(b);

  // Equal priority (no open doc, no focus) -> id ascending picks `a`.
  const r1 = await a.ask('submit', {requestId: 'r1', link: 'deskdoc://open/alpha/intro?anchor=first'});
  assert.equal(r1.status, 'opened');
  assert.equal(r1.owner, 'a');
  const sa = await until(() => a.ask('snapshot'), s => s.renders === 1);
  assert.equal(sa.current.title, 'INTRO');
  assert.equal(sa.current.anchor, 'first');
  assert.equal(sa.current.requestId, 'r1');
  assert.equal(sa.focuses, 1);
  assert.equal((await a2.ask('snapshot')).renders, 0);
  assert.equal((await b.ask('snapshot')).renders, 0);

  // Duplicate id + parsed link through the host entry returns the same result
  // and performs no second load/render.
  const dup = await host.ask('submit', {requestId: 'r1', link: 'deskdoc://open/alpha/intro?anchor=first'});
  assert.deepEqual(dup, r1);
  assert.equal((await a.ask('snapshot')).renders, 1);

  // Focus priority beats id order: focus a2, then an alpha/api link goes to a2.
  await a2.ask('focused', {value: true});
  await until(() => host.ask('snapshot'), s => {
    const w = s.windows && s.windows.find(x => x.id === 'a2');
    return w && w.focused === true;
  });
  const r2 = await host.ask('submit', {requestId: 'r2', link: 'deskdoc://open/alpha/api?anchor=ref'});
  assert.equal(r2.status, 'opened');
  assert.equal(r2.owner, 'a2');
  const sa2 = await until(() => a2.ask('snapshot'), s => s.renders === 1);
  assert.equal(sa2.current.doc, 'api');
  assert.equal(sa2.current.anchor, 'ref');
  assert.equal(sa2.focuses, 1);
  assert.equal((await a.ask('snapshot')).renders, 1);

  // A beta-window caller submitting an alpha link is still scheduled by the
  // host according to the LINK workspace (here alpha capacity above); and a
  // beta link is served only by the beta window.
  const r3 = await b.ask('submit', {requestId: 'r3', link: 'deskdoc://open/beta/usage?anchor=beta'});
  assert.equal(r3.owner, 'b');
  const sb = await until(() => b.ask('snapshot'), s => s.renders === 1);
  assert.equal(sb.current.doc, 'usage');
  assert.equal(sb.current.anchor, 'beta');
  assert.equal((await a.ask('snapshot')).renders, 1);
  assert.equal((await a2.ask('snapshot')).renders, 1);

  console.log('BASELINE sysend workers (dispatcher): alpha intro owner=a anchor=first; duplicate stable; focus a2 wins api; beta usage owner=b; isolated contexts verified');
} finally {
  await Promise.all(workers.map(w => w.close()));
}
