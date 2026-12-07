import {EventEmitter} from 'node:events';
import cls from '../vendor/cls/context.cjs';

const namespaces = [];

function makeNamespace(name) {
  const ns = cls.createNamespace(name);
  namespaces.push(name);
  return ns;
}

function cleanup() {
  for (const name of namespaces.splice(0)) {
    try { cls.destroyNamespace(name); } catch { /* already gone */ }
  }
}

/* -------------------------------------------------------------------------
 * identity: the context belongs to each registration slot, not to the
 * listener function object.
 * ---------------------------------------------------------------------- */
export async function identity(check) {
  const ns = makeNamespace('reg-identity');
  const ns2 = makeNamespace('reg-identity-second');

  // The same business callback registered on two emitters from two requests.
  const east = new EventEmitter();
  const west = new EventEmitter();
  ns.bindEmitter(east);
  ns.bindEmitter(west);

  const seen = [];
  function callback(value) {
    seen.push([ns.get('id'), value, this === east ? 'east' : this === west ? 'west' : 'other']);
  }

  ns.run(() => { ns.set('id', 'A'); east.on('result', callback); });
  ns.run(() => { ns.set('id', 'B'); west.on('result', callback); });
  east.emit('result', 1);
  west.emit('result', 2);

  check(JSON.stringify(seen) === JSON.stringify([['A', 1, 'east'], ['B', 2, 'west']]),
    'same callback on two emitters kept A/B instead of ' + JSON.stringify(seen));
  check(ns.active === null, 'namespace leaked its active context after the first emit');

  // The same callback registered twice on one event: each slot keeps C or D.
  const shared = new EventEmitter();
  ns.bindEmitter(shared);
  const twice = [];
  function duplicate(value) {
    twice.push([ns.get('id'), value]);
  }
  ns.run(() => { ns.set('id', 'C'); shared.on('result', duplicate); });
  ns.run(() => { ns.set('id', 'D'); shared.on('result', duplicate); });
  shared.emit('result', 'x');

  check(JSON.stringify(twice) === JSON.stringify([['C', 'x'], ['D', 'x']]),
    'duplicate registration on one event both read one context: ' + JSON.stringify(twice));
  check(shared.listeners('result').length === 2 && shared.listeners('result')[0] === duplicate,
    'listeners() did not report both original callback slots');
  check(shared.rawListeners('result').length === 2,
    'rawListeners() did not report both registration slots');

  // Different event names occupied by the same function stay independent too.
  const events = new EventEmitter();
  ns.bindEmitter(events);
  const byEvent = [];
  function sharedFn(which) { byEvent.push([which, ns.get('id')]); }
  ns.run(() => { ns.set('id', 'alpha'); events.on('a', () => sharedFn('a')); });
  ns.run(() => { ns.set('id', 'beta'); events.on('b', () => sharedFn('b')); });
  events.emit('a');
  events.emit('b');
  check(JSON.stringify(byEvent) === JSON.stringify([['a', 'alpha'], ['b', 'beta']]),
    'event names were not given their own captured contexts: ' + JSON.stringify(byEvent));

  // Two bound namespaces must both be active in every callback.
  ns2.bindEmitter(east);
  const pair = [];
  ns.run(() => {
    ns.set('id', 'request-1');
    ns2.run(() => {
      ns2.set('name', 'tenant-east');
      east.on('pair', () => pair.push([ns.get('id'), ns2.get('name')]));
    });
  });
  east.emit('pair');
  check(JSON.stringify(pair) === JSON.stringify([['request-1', 'tenant-east']]),
    'two namespaces were not both active: ' + JSON.stringify(pair));
  check(ns.active === null && ns2.active === null,
    'a namespace did not restore its caller context after a paired emit');

  // A registration made before bindEmitter stays ambient: it sees the
  // emitting caller's environment, not an older registration's context.
  const ambient = new EventEmitter();
  const ambientSeen = [];
  function ambientFn() { ambientSeen.push(ns.get('id')); }
  ambient.on('x', ambientFn);
  ns.bindEmitter(ambient);
  ns.run(() => { ns.set('id', 'emit-time'); ambient.emit('x'); });
  check(JSON.stringify(ambientSeen) === JSON.stringify(['emit-time']),
    'pre-binding registration did not remain ambient: ' + JSON.stringify(ambientSeen));

  // A registration made outside any context while bound stays ambient.
  const outside = new EventEmitter();
  ns.bindEmitter(outside);
  const outsideSeen = [];
  outside.on('x', () => outsideSeen.push(ns.get('id')));
  ns.run(() => { ns.set('id', 'later'); outside.emit('x'); });
  check(JSON.stringify(outsideSeen) === JSON.stringify(['later']),
    'outside-context registration did not use the emit-time environment');

  // A namespace bound later must not retroactively rewrite existing slots.
  const late = new EventEmitter();
  ns.bindEmitter(late);
  const lateSeen = [];
  ns.run(() => { ns.set('id', 'early'); late.on('x', () => lateSeen.push([ns.get('id'), ns2.get('id')])); });
  ns2.bindEmitter(late);
  late.emit('x');
  check(lateSeen.length === 1 && lateSeen[0][0] === 'early',
    'the first namespace context was lost after a later binding');
  check(lateSeen[0][1] === undefined,
    'a later-bound namespace incorrectly captured an earlier registration');
  ns2.run(() => { ns2.set('id', 'late'); late.emit('x'); });
  check(lateSeen.length === 2 && lateSeen[1][0] === 'early' && lateSeen[1][1] === 'late',
    'ambient fallback did not track the emitting caller for the later namespace');

  check(ns.active === null && ns2.active === null, 'identity scenarios left an active context behind');
  cleanup();
}

/* -------------------------------------------------------------------------
 * native: observable EventEmitter semantics must match a fresh, unbound
 * native emitter apart from context values.
 * ---------------------------------------------------------------------- */

function labels(emitter, functions) {
  function identity(fn) {
    if (!fn) return String(fn);
    if (functions.has(fn)) return functions.get(fn);
    if (typeof fn.listener === 'function' && functions.has(fn.listener)) {
      return functions.get(fn.listener) + '*';
    }
    return '<' + (fn.name || 'anonymous') + '>';
  }
  return {identity};
}

function runScenario(emitter) {
  const log = [];
  const functions = new Map();
  const {identity} = labels(emitter, functions);

  emitter.on('newListener', (type, listener) => log.push(['new', String(type), identity(listener)]));
  emitter.on('removeListener', (type, listener) => log.push(['remove', String(type), identity(listener)]));

  let a;
  let b;
  a = function a() { log.push(['call', 'a']); };
  b = function b() { log.push(['call', 'b']); };
  functions.set(a, 'a');
  functions.set(b, 'b');

  const returned = [];
  returned.push(emitter.on('x', a) === emitter);
  returned.push(emitter.on('x', b) === emitter);
  returned.push(emitter.prependListener('x', a) === emitter);
  returned.push(emitter.once('x', b) === emitter);
  returned.push(emitter.prependOnceListener('x', a) === emitter);
  log.push(['returns', returned.join(',')]);

  const raw = emitter.rawListeners('x');
  log.push(['raw', raw.map(identity).join(',')]);
  const plain = emitter.listeners('x');
  log.push(['listeners', plain.map(identity).join(',')]);
  log.push(['counts', emitter.listenerCount('x'), emitter.listenerCount('x', a), emitter.listenerCount('x', b).toString()]);
  log.push(['names', emitter.eventNames().map(String).join(','), emitter.listenerCount('x').toString()]);

  emitter.emit('x');
  emitter.emit('x');
  emitter.emit('x');

  // Removing by the original function removes the last matching slot only.
  emitter.removeListener('x', b);
  log.push(['after-last-remove', emitter.listeners('x').map(identity).join(','), emitter.listenerCount('x').toString()]);
  emitter.emit('x');

  emitter.removeListener('x', a);
  log.push(['after-more-remove', emitter.listeners('x').map(identity).join(','), emitter.listenerCount('x').toString()]);
  emitter.emit('x');

  emitter.removeAllListeners('x');
  log.push(['after-all', emitter.listeners('x').length.toString(), emitter.listenerCount('x').toString()]);
  emitter.emit('x');

  // Symbol event names follow the same registration/capture path.
  const symbol = Symbol('sym');
  function symFn() { log.push(['call', 'sym']); }
  functions.set(symFn, 'sym');
  emitter.on(symbol, symFn);
  log.push(['symbol-name', emitter.eventNames().includes(symbol).toString()]);
  emitter.emit(symbol);
  emitter.removeListener(symbol, symFn);
  log.push(['symbol-after', emitter.listenerCount(symbol).toString()]);

  return log;
}

export async function native(check) {
  const ns = makeNamespace('reg-native');
  const bound = new EventEmitter();
  const control = new EventEmitter();
  ns.bindEmitter(bound);

  const boundLog = runScenario(bound);
  const controlLog = runScenario(control);

  // The control emitter's removeListener observer sees Node's own once
  // wrapper for a slot that is removed from inside emit(); the documented
  // contract is that meta-event observers see the original callback identity.
  // Normalise that native quirk before comparing the observable semantics.
  function normalize(log) {
    return log.map(entry => entry.map(part => String(part).replace(/\*/g, '')));
  }

  check(JSON.stringify(normalize(boundLog)) === JSON.stringify(normalize(controlLog)),
    'bound emitter observably diverged from native:\nbound=' + JSON.stringify(boundLog) +
    '\ncontrol=' + JSON.stringify(controlLog));

  // Meta-events must never receive one of our private dispatchers.
  const meta = new EventEmitter();
  ns.bindEmitter(meta);
  const observers = [];
  const realA = function realA() {};
  const realB = function realB() {};
  meta.on('newListener', (type, listener) => {
    if (type !== 'newListener' && type !== 'removeListener') observers.push(['new', listener]);
  });
  meta.on('removeListener', (type, listener) => {
    if (type !== 'newListener' && type !== 'removeListener') observers.push(['remove', listener]);
  });
  ns.run(() => { ns.set('id', 'meta'); meta.on('m', realA); meta.once('m', realB); });
  meta.emit('m');
  meta.removeListener('m', realA);
  const invalid = observers.filter(([, listener]) =>
    listener !== realA && listener !== realB && listener.listener !== realA && listener.listener !== realB);
  check(invalid.length === 0, 'meta-event observers saw a private wrapper: ' + invalid.length);

  // once: the raw listener is a native-style wrapper with .listener identity,
  // listeners() exposes the original, and invocation removes before running.
  const one = new EventEmitter();
  ns.bindEmitter(one);
  let callCount = 0;
  function recursive() {
    callCount++;
    one.emit('go');
  }
  ns.run(() => { ns.set('id', 'once'); one.once('go', recursive); });
  const rawOnce = one.rawListeners('go')[0];
  check(rawOnce.listener === recursive && one.listeners('go')[0] === recursive,
    'once did not expose the original callback through listeners/rawListeners');
  one.emit('go');
  check(callCount === 1, 'once ran more than once during a recursive emit: ' + callCount);
  check(one.listenerCount('go') === 0, 'once did not remove itself before invoking');

  // prependOnceListener must fire first and remove before invoking.
  const prependOnce = new EventEmitter();
  ns.bindEmitter(prependOnce);
  const order = [];
  function plainHead() { order.push('head'); }
  function prepended() { order.push('once'); }
  ns.run(() => { ns.set('id', 'prepend'); prependOnce.on('e', plainHead); prependOnce.prependOnceListener('e', prepended); });
  prependOnce.emit('e');
  prependOnce.emit('e');
  check(JSON.stringify(order) === JSON.stringify(['once', 'head', 'head']),
    'prependOnceListener order/removal diverged: ' + JSON.stringify(order));

  // listiners must return original identities even with duplicate functions.
  const duplicates = new EventEmitter();
  ns.bindEmitter(duplicates);
  function dup() { /* noop */ }
  ns.run(() => { ns.set('id', 'dup-1'); duplicates.on('d', dup); });
  ns.run(() => { ns.set('id', 'dup-2'); duplicates.on('d', dup); });
  check(duplicates.listeners('d').every(fn => fn === dup),
    'listeners() leaked a private wrapper for duplicate functions');
  check(duplicates.rawListeners('d').every(fn => fn === dup),
    'rawListeners() leaked a private wrapper for duplicate plain functions');
  duplicates.removeListener('d', dup);
  check(duplicates.listenerCount('d') === 1,
    'removeListener did not remove exactly the last matching slot');

  cleanup();
}

/* -------------------------------------------------------------------------
 * lifecycle: reentrancy, throw restoration, microtask inheritance and idempotent
 * bindEmitter.
 * ---------------------------------------------------------------------- */
export async function lifecycle(check) {
  const ns = makeNamespace('reg-life');
  const ns2 = makeNamespace('reg-life-second');

  // Same-event nested emit with an add and a remove inside the listener.
  // The outer listener removes itself during dispatch (so the nested emit is
  // not recursive), adds an inner listener, and emits the same event again.
  const emitter = new EventEmitter();
  ns.bindEmitter(emitter);
  const sequence = [];
  function inner() { sequence.push(['inner', ns.get('id')]); }
  function outer() {
    sequence.push(['outer', ns.get('id')]);
    emitter.removeListener('same', outer);
    ns.run(() => {
      ns.set('id', 'nested');
      emitter.on('same', inner);
    });
    emitter.emit('same');
  }
  ns.run(() => { ns.set('id', 'root'); emitter.on('same', outer); });
  emitter.emit('same');
  check(JSON.stringify(sequence) === JSON.stringify([['outer', 'root'], ['inner', 'nested']]),
    'nested emit used the wrong contexts: ' + JSON.stringify(sequence));
  check(emitter.listeners('same').length === 1 && ns.active === null,
    'nested add/remove corrupted the listener list or leaked context');
  sequence.length = 0;
  emitter.emit('same');
  check(JSON.stringify(sequence) === JSON.stringify([['inner', 'nested']]),
    'a listener removed during a nested emit was resurrected: ' + JSON.stringify(sequence));

  // Same-event nested emit must not launder additions made in the outer
  // listener into the current dispatch, and must not drop removals performed
  // during the nested dispatch.
  const nestedRemoval = new EventEmitter();
  ns.bindEmitter(nestedRemoval);
  const nestedLog = [];
  function doomed() { nestedLog.push(['doomed', ns.get('id')]); }
  function nested() {
    nestedLog.push(['nested', ns.get('id')]);
    nestedRemoval.removeListener('nest', doomed);
  }
  function opener() {
    nestedLog.push(['opener', ns.get('id')]);
    if (nestedRemoval.listenerCount('nest') === 2) {
      nestedRemoval.on('nest', nested);
      nestedRemoval.emit('nest');
    }
  }
  ns.run(() => { ns.set('id', 'open'); nestedRemoval.on('nest', doomed); nestedRemoval.on('nest', opener); });
  nestedRemoval.emit('nest');
  check(JSON.stringify(nestedLog) === JSON.stringify([
    ['doomed', 'open'], ['opener', 'open'], ['doomed', 'open'], ['opener', 'open'], ['nested', 'open']
  ]), 'same-event nested dispatch diverged from native: ' + JSON.stringify(nestedLog));
  nestedLog.length = 0;
  nestedRemoval.emit('nest');
  check(JSON.stringify(nestedLog) === JSON.stringify([
    ['opener', 'open'], ['opener', 'open'], ['nested', 'open'], ['nested', 'open'], ['nested', 'open']
  ]), 'listener removed during nested dispatch was resurrected: ' + JSON.stringify(nestedLog));

  // Removing a listener during dispatch keeps the current native snapshot.
  const snapshot = new EventEmitter();
  ns.bindEmitter(snapshot);
  const snapLog = [];
  function second() { snapLog.push('second'); }
  function first() {
    snapLog.push('first');
    snapshot.removeListener('evt', second);
  }
  ns.run(() => { ns.set('id', 'snap'); snapshot.on('evt', first); snapshot.on('evt', second); });
  snapshot.emit('evt');
  check(JSON.stringify(snapLog) === JSON.stringify(['first', 'second']),
    'removal during dispatch dropped a listener from the current snapshot');
  snapLog.length = 0;
  snapshot.emit('evt');
  check(JSON.stringify(snapLog) === JSON.stringify(['first']),
    'removed listener still ran on a later emit');

  // Adding a listener during dispatch only affects the next emit.
  const adding = new EventEmitter();
  ns.bindEmitter(adding);
  const addLog = [];
  function added() { addLog.push('added'); }
  function adder() {
    addLog.push('adder');
    adding.on('evt', added);
  }
  ns.run(() => { ns.set('id', 'add'); adding.on('evt', adder); });
  adding.emit('evt');
  check(JSON.stringify(addLog) === JSON.stringify(['adder']),
    'listener added during dispatch ran in the same emit');
  adding.emit('evt');
  check(JSON.stringify(addLog) === JSON.stringify(['adder', 'adder', 'added']),
    'listener added during dispatch was missing from the next emit');

  // Reentrant newListener registers another callback; it must get its own
  // capture, not the outer registration's context.
  const reentrant = new EventEmitter();
  ns.bindEmitter(reentrant);
  const reentrantLog = [];
  let innerAdded = false;
  function outerCb() { reentrantLog.push(['outer', ns.get('id')]); }
  function innerCb() { reentrantLog.push(['inner', ns.get('id')]); }
  reentrant.on('newListener', (type, listener) => {
    if (type === 'r' && listener === outerCb && !innerAdded) {
      innerAdded = true;
      ns.run(() => {
        ns.set('id', 'inner');
        reentrant.on('r', innerCb);
      });
    }
  });
  ns.run(() => { ns.set('id', 'outer'); reentrant.on('r', outerCb); });
  reentrant.emit('r');
  check(JSON.stringify(reentrantLog) === JSON.stringify([['inner', 'inner'], ['outer', 'outer']]),
    'reentrant newListener attached the outer context to the inner slot: ' + JSON.stringify(reentrantLog));

  // Exception identity and context restoration across two namespaces.
  const thrower = new EventEmitter();
  ns.bindEmitter(thrower);
  ns2.bindEmitter(thrower);
  const thrown = new TypeError('lifecycle boom');
  const received = [];
  function boom(a, b) {
    received.push([a, b, this === thrower, ns.get('id'), ns2.get('id')]);
    throw thrown;
  }
  ns.run(() => {
    ns.set('id', 'one');
    ns2.run(() => {
      ns2.set('id', 'two');
      thrower.on('boom', boom);
    });
  });
  let caught = null;
  try {
    thrower.emit('boom', 1, 2);
  } catch (error) {
    caught = error;
  }
  check(caught === thrown && caught instanceof TypeError && caught.message === 'lifecycle boom',
    'throw did not preserve the original error identity/message');
  check(received.length === 1 && received[0][0] === 1 && received[0][1] === 2 && received[0][2] === true,
    'receiver or arguments were not preserved through the hook chain: ' + JSON.stringify(received));
  check(received[0][3] === 'one' && received[0][4] === 'two',
    'throw path did not expose both captured namespace contexts');
  check(ns.active === null && ns2.active === null,
    'throw path did not restore the emitting caller context for every namespace');

  // Normal return restores the emit caller's prior active context.
  const normal = new EventEmitter();
  ns.bindEmitter(normal);
  ns.run(() => { ns.set('id', 'before'); normal.on('n', () => {}); });
  ns.run(() => {
    ns.set('id', 'caller');
    normal.emit('n');
    check(ns.active && ns.get('id') === 'caller',
      'normal emit did not restore the emitting caller context');
  });
  check(ns.active === null, 'run left context active after the normal-return check');

  // Microtasks and Promises created inside a listener inherit its captured
  // registration context.
  const asyncEmitter = new EventEmitter();
  ns.bindEmitter(asyncEmitter);
  const asyncRows = [];
  ns.run(() => { ns.set('id', 'async-captured'); asyncEmitter.on('a', () => {
    queueMicrotask(() => asyncRows.push(['microtask', ns.get('id')]));
    Promise.resolve().then(() => asyncRows.push(['promise', ns.get('id')]));
  }); });
  asyncEmitter.emit('a');
  await new Promise(resolve => queueMicrotask(resolve));
  await Promise.resolve();
  check(JSON.stringify(asyncRows) === JSON.stringify([
    ['microtask', 'async-captured'],
    ['promise', 'async-captured']
  ]), 'microtask/Promise did not inherit registration context: ' + JSON.stringify(asyncRows));

  // Repeating bindEmitter must not stack duplicate hook layers or duplicate
  // once executions.
  const repeat = new EventEmitter();
  ns.bindEmitter(repeat);
  ns.bindEmitter(repeat);
  ns.bindEmitter(repeat);
  let repeatCalls = 0;
  function onceFn() { repeatCalls++; }
  ns.run(() => { ns.set('id', 'repeat'); repeat.once('once', onceFn); });
  repeat.emit('once');
  repeat.emit('once');
  check(repeatCalls === 1, 'repeated bindEmitter duplicated the once layer: ' + repeatCalls);
  check(repeat.listenerCount('once') === 0, 'repeated bindEmitter broke once removal');

  // A null capture (ambient registration) leaves emit-time context alone.
  const ambientEmitter = new EventEmitter();
  ns.bindEmitter(ambientEmitter);
  const ambientRows = [];
  ambientEmitter.on('m', () => ambientRows.push(ns.get('id')));
  ns.run(() => { ns.set('id', 'ambient-emit'); ambientEmitter.emit('m'); });
  check(JSON.stringify(ambientRows) === JSON.stringify(['ambient-emit']),
    'null context capture altered the emit-time environment: ' + JSON.stringify(ambientRows));

  // removeAllListeners cleans slots and eventNames empties as native.
  const cleanupEmitter = new EventEmitter();
  ns.bindEmitter(cleanupEmitter);
  ns.run(() => { ns.set('id', 'cleanup'); cleanupEmitter.on('c1', () => {}); cleanupEmitter.on('c2', () => {}); });
  cleanupEmitter.removeAllListeners();
  check(cleanupEmitter.eventNames().length === 0 && cleanupEmitter.listenerCount('c1') === 0,
    'removeAllListeners left registration slots behind');

  check(ns.active === null && ns2.active === null, 'lifecycle scenarios left an active context behind');
  cleanup();
}
