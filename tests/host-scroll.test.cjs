// @flow
/* eslint-disable no-console */

const {test} = require('node:test');
const assert = require('node:assert/strict');

// The production modules capture `window` at import time to pick their
// animation-frame implementation. Node 26 exposes `self` without timers, so
// install a minimal window/document before loading them; this lets the real
// requestAnimationTimeout implementation run on Node timers.
const documentStub = {
  body: {style: {pointerEvents: 'auto'}},
  documentElement: null,
};
global.document = documentStub;
global.Element = class Element {};
global.window = {
  innerHeight: 0,
  innerWidth: 0,
  scrollX: 0,
  scrollY: 0,
  requestAnimationFrame(callback) {
    return setTimeout(() => callback(Date.now()), 16);
  },
  cancelAnimationFrame(id) {
    clearTimeout(id);
  },
};

require('../tools/register.cjs');

const WindowScroller = require('../source/WindowScroller/WindowScroller').default;
const {
  registerScrollListener,
  unregisterScrollListener,
} = require('../source/WindowScroller/utils/onScroll');

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

/**
 * A scroll host that records its listeners. These tests intentionally avoid
 * pretending to measure DOM geometry; they exercise the subscription groups,
 * timers and listener hand-off only. Real scroll positions and geometry are
 * verified in the browser demo.
 */
function createHost(name) {
  const listeners = new Set();
  const host = {
    name,
    scrollTop: 0,
    scrollLeft: 0,
    get listenerCount() {
      return listeners.size;
    },
    addEventListener(type, listener) {
      if (type === 'scroll') {
        listeners.add(listener);
      }
    },
    removeEventListener(type, listener) {
      if (type === 'scroll') {
        listeners.delete(listener);
      }
    },
    dispatchScroll() {
      // Snapshot before dispatch, like a real DOM event would.
      [...listeners].forEach(listener => {
        listener({currentTarget: host, target: host, type: 'scroll'});
      });
    },
  };
  return host;
}

function createInstance(host, interval) {
  // Construct with a null host so no DOM measurement happens, then attach the
  // fake host. The production instance methods are used unchanged.
  const instance = new WindowScroller({
    scrollElement: null,
    scrollingResetTimeInterval: interval,
    serverHeight: 0,
    serverWidth: 0,
    onScroll: ({scrollLeft, scrollTop}) => {
      instance.scrollEvents.push({scrollLeft, scrollTop});
    },
    onResize: () => {},
  });

  instance.props.scrollElement = host;
  instance.props.scrollingResetTimeInterval = interval;
  instance.state = {
    height: 0,
    width: 0,
    isScrolling: false,
    scrollLeft: 0,
    scrollTop: 0,
  };
  instance._isMounted = true;
  instance._positionFromTop = 0;
  instance._positionFromLeft = 0;

  instance.resetEvents = [];
  instance.scrollEvents = [];
  instance.setState = updater => {
    const next =
      typeof updater === 'function' ? updater(instance.state, instance.props) : updater;
    if (next && next.isScrolling === false) {
      instance.resetEvents.push({
        at: Date.now(),
        scrollElement: instance.props.scrollElement,
      });
    }
    Object.assign(instance.state, next);
  };

  return instance;
}

function scrollHost(instance) {
  instance.props.scrollElement.dispatchScroll();
}

test('host A and host B have independent quiet periods', async () => {
  const hostA = createHost('A');
  const hostB = createHost('B');
  const a = createInstance(hostA, 100);
  const b = createInstance(hostB, 400);

  registerScrollListener(a, hostA);
  registerScrollListener(b, hostB);

  // A scrolls at t=0 with a 100ms quiet period, B scrolls at t~80 with 400ms.
  const start = Date.now();
  scrollHost(a);
  await sleep(80);
  scrollHost(b);

  // Poll rather than assume an exact scheduler wake-up: A must flip while
  // B is still true, and B must not inherit A's elapsed time.
  let aResetAt = null;
  while (Date.now() - start < 300) {
    if (a.state.isScrolling === false) {
      aResetAt = Date.now() - start;
      break;
    }
    await sleep(10);
  }

  assert.ok(aResetAt !== null, 'A reset within its own 100ms quiet period');
  assert.ok(
    aResetAt >= 90 && aResetAt < 300,
    `A reset around its own 100ms interval (observed ${aResetAt}ms)`,
  );
  assert.equal(b.state.isScrolling, true, 'B still inside its own 400ms window');
  assert.equal(b.resetEvents.length, 0);

  // B resets based on its own scroll time, not when A scrolled.
  let bResetAt = null;
  while (Date.now() - start < 700) {
    if (b.state.isScrolling === false) {
      bResetAt = Date.now() - start;
      break;
    }
    await sleep(10);
  }

  assert.ok(bResetAt !== null, 'B eventually resets');
  assert.ok(
    bResetAt >= 380,
    `B waited for its own 400ms interval (observed ${bResetAt}ms)`,
  );
  assert.equal(a.resetEvents.length, 1);
  assert.equal(b.resetEvents.length, 1);

  unregisterScrollListener(a, hostA);
  unregisterScrollListener(b, hostB);
  assert.equal(hostA.listenerCount, 0);
  assert.equal(hostB.listenerCount, 0);
});

test('a single host with different intervals does not reset before its own maximum', async () => {
  const host = createHost('A');
  const quick = createInstance(host, 100);
  const slow = createInstance(host, 400);

  registerScrollListener(quick, host);
  registerScrollListener(slow, host);
  scrollHost(quick);

  await sleep(130);
  assert.equal(quick.state.isScrolling, true, 'still inside shared 400ms reset');

  await sleep(330);
  assert.equal(quick.state.isScrolling, false);
  assert.equal(slow.state.isScrolling, false);

  unregisterScrollListener(quick, host);
  unregisterScrollListener(slow, host);
});

test('scrolling one host never marks subscribers of another host as scrolling', async () => {
  const hostA = createHost('A');
  const hostB = createHost('B');
  const a = createInstance(hostA, 100);
  const b = createInstance(hostB, 100);

  registerScrollListener(a, hostA);
  registerScrollListener(b, hostB);

  scrollHost(a);
  assert.equal(a.state.isScrolling, true);
  assert.equal(b.state.isScrolling, false);

  scrollHost(b);
  assert.equal(a.state.isScrolling, true);
  assert.equal(b.state.isScrolling, true);

  await sleep(260);
  assert.equal(a.state.isScrolling, false);
  assert.equal(b.state.isScrolling, false);

  unregisterScrollListener(a, hostA);
  unregisterScrollListener(b, hostB);
});

test('subscribers sharing a host use the largest scrollingResetTimeInterval', async () => {
  const host = createHost('A');
  const quick = createInstance(host, 100);
  const patient = createInstance(host, 400);

  registerScrollListener(quick, host);
  registerScrollListener(patient, host);

  assert.equal(host.listenerCount, 1, 'one shared scroll listener for the host');

  scrollHost(quick); // The event is shared, so it starts both quiet periods.
  assert.equal(quick.state.isScrolling, true);
  assert.equal(patient.state.isScrolling, true);

  await sleep(170); // past quick's own interval, before the shared maximum
  assert.equal(quick.state.isScrolling, true);
  assert.equal(patient.state.isScrolling, true);

  await sleep(360); // past the shared 400ms maximum
  assert.equal(quick.state.isScrolling, false);
  assert.equal(patient.state.isScrolling, false);

  unregisterScrollListener(quick, host);
  assert.equal(host.listenerCount, 1, 'remaining subscriber keeps shared listener');
  assert.equal(patient.state.isScrolling, false);

  unregisterScrollListener(patient, host);
  assert.equal(host.listenerCount, 0);
});

test('removing the last subscriber for a host removes only that host listener and pending reset', async () => {
  const hostA = createHost('A');
  const hostB = createHost('B');
  const a = createInstance(hostA, 100);
  const b = createInstance(hostB, 200);

  registerScrollListener(a, hostA);
  registerScrollListener(b, hostB);

  scrollHost(a);
  scrollHost(b);
  assert.equal(hostA.listenerCount, 1);
  assert.equal(hostB.listenerCount, 1);

  unregisterScrollListener(a, hostA);

  assert.equal(hostA.listenerCount, 0, 'A listener removed immediately');
  assert.equal(hostB.listenerCount, 1, 'B listener untouched');

  // A's queued reset must not run after its last subscription is gone.
  await sleep(300);
  assert.equal(a.resetEvents.length, 0, 'queued A reset was cancelled');
  assert.equal(a.state.isScrolling, true);
  assert.equal(b.resetEvents.length, 1, 'B reset still ran on its own schedule');

  unregisterScrollListener(b, hostB);
});

test('a queued reset from the previous host cannot modify a migrated instance', async () => {
  const hostA = createHost('A');
  const hostB = createHost('B');
  const migrating = createInstance(hostA, 100);
  // Keep A alive so its pending timer is not simply cancelled; only the
  // instance membership check can protect the migrated component.
  const remainingA = createInstance(hostA, 400);

  registerScrollListener(migrating, hostA);
  registerScrollListener(remainingA, hostA);

  scrollHost(migrating);
  assert.equal(migrating.state.isScrolling, true);
  assert.equal(remainingA.state.isScrolling, true);

  // Emulate WindowScroller#componentDidUpdate's hand-off.
  unregisterScrollListener(migrating, hostA);
  migrating.props.scrollElement = hostB;
  registerScrollListener(migrating, hostB);
  migrating.state.isScrolling = false; // new host starts quiet

  await sleep(480); // A's shared 400ms timer fires, using its own membership list
  assert.equal(migrating.state.isScrolling, false);
  assert.deepEqual(
    migrating.resetEvents,
    [],
    'old host timer did not call the migrated instance',
  );
  assert.equal(remainingA.state.isScrolling, false, 'remaining A subscriber reset');

  // The migrated instance now responds to B.
  scrollHost(migrating);
  assert.equal(migrating.state.isScrolling, true);
  await sleep(180);
  assert.equal(migrating.state.isScrolling, false);

  unregisterScrollListener(remainingA, hostA);
  unregisterScrollListener(migrating, hostB);
});

test('stale host callbacks invoked directly after migration are ignored', () => {
  const hostA = createHost('A');
  const hostB = createHost('B');
  const migrating = createInstance(hostA, 100);

  registerScrollListener(migrating, hostA);
  migrating.state.isScrolling = true;

  // Emulate a callback that was queued by the old host and fires only after
  // the instance has been handed off to B.
  migrating.props.scrollElement = hostB;
  unregisterScrollListener(migrating, hostA);
  registerScrollListener(migrating, hostB);
  migrating.state.isScrolling = false;

  migrating.__handleWindowScrollEvent(hostA);
  assert.deepEqual(migrating.scrollEvents, [], 'old host scroll ignored');
  assert.equal(migrating.state.isScrolling, false);

  migrating.__resetIsScrolling(hostA);
  assert.deepEqual(migrating.resetEvents, [], 'old host reset ignored');

  // The same callbacks with the current host are honored.
  migrating.__handleWindowScrollEvent(hostB);
  assert.equal(migrating.scrollEvents.length, 1);
  migrating.__resetIsScrolling(hostB);
  assert.equal(migrating.resetEvents.length, 1);

  unregisterScrollListener(migrating, hostB);
});

test('a callback queued before unmount cannot update an unmounted instance', async () => {
  const hostA = createHost('A');
  const a = createInstance(hostA, 100);

  registerScrollListener(a, hostA);
  scrollHost(a);
  assert.equal(a.state.isScrolling, true);

  // Emulate componentWillUnmount while the host timer is still pending.
  a._isMounted = false;
  unregisterScrollListener(a, hostA);
  assert.equal(hostA.listenerCount, 0);

  a.__resetIsScrolling(hostA);
  assert.deepEqual(a.resetEvents, [], 'unmounted instance not reset');
});

test('registering the same instance twice does not duplicate its subscription', () => {
  const host = createHost('A');
  const a = createInstance(host, 100);

  registerScrollListener(a, host);
  registerScrollListener(a, host);
  assert.equal(host.listenerCount, 1);

  scrollHost(a);
  assert.equal(a.scrollEvents.length, 1, 'one event is handled once per instance');

  unregisterScrollListener(a, host);
  unregisterScrollListener(a, host);
  assert.equal(host.listenerCount, 0, 'idempotent unregister');
});

test('migration to null drops the listener and clears relative state', () => {
  const hostA = createHost('A');
  const a = createInstance(hostA, 100);
  a._child = {}; // avoid ReactDOM.findDOMNode without a mounted component

  registerScrollListener(a, hostA);
  scrollHost(a);
  assert.equal(a.state.isScrolling, true);
  assert.equal(hostA.listenerCount, 1);

  // Emulate componentDidUpdate to null.
  unregisterScrollListener(a, hostA);
  a.props.scrollElement = null;
  a.updatePosition(null);

  assert.equal(hostA.listenerCount, 0);
  assert.equal(a.state.isScrolling, false);
  assert.equal(a.state.scrollTop, 0);
  assert.equal(a.state.scrollLeft, 0);
  assert.equal(a._positionFromTop, 0);
  assert.equal(a._positionFromLeft, 0);
  assert.deepEqual(a.state.height, 0);
  assert.deepEqual(a.state.width, 0);
});

test('body pointer-events are owned only by the window subscription group', async () => {
  // animationFrame has already captured its fallback timer, so defining a
  // window global now only affects the host runtime checks.
  const listeners = new Set();
  const fakeWindow = {
    scrollX: 0,
    scrollY: 0,
    get listenerCount() {
      return listeners.size;
    },
    addEventListener(type, listener) {
      if (type === 'scroll') listeners.add(listener);
    },
    removeEventListener(type, listener) {
      if (type === 'scroll') listeners.delete(listener);
    },
    dispatchScroll() {
      [...listeners].forEach(listener => {
        listener({currentTarget: fakeWindow, target: fakeWindow, type: 'scroll'});
      });
    },
  };

  const savedWindow = global.window;
  const savedDocument = global.document;
  global.window = fakeWindow;
  global.document = {
    body: {style: {pointerEvents: 'auto'}},
  };

  const windowInstance = createInstance(fakeWindow, 100);
  const hostB = createHost('B');
  const containerInstance = createInstance(hostB, 400);

  registerScrollListener(windowInstance, fakeWindow);
  registerScrollListener(containerInstance, hostB);

  fakeWindow.scrollY = 10;
  fakeWindow.dispatchScroll();
  assert.equal(document.body.style.pointerEvents, 'none');
  assert.equal(windowInstance.state.isScrolling, true);

  // Container activity while the page is scrolling must not extend or restore
  // the window-owned pointer-events state.
  hostB.dispatchScroll();
  await sleep(60);
  assert.equal(document.body.style.pointerEvents, 'none');

  await sleep(150); // past the window interval
  assert.equal(document.body.style.pointerEvents, 'auto', 'window restored pointer-events');
  assert.equal(windowInstance.state.isScrolling, false);
  assert.equal(containerInstance.state.isScrolling, true, 'container keeps its own period');

  // Container scrolling afterwards must never disable page pointer events.
  hostB.dispatchScroll();
  assert.equal(document.body.style.pointerEvents, 'auto');

  // Removing the last window subscriber restores immediately, even though a
  // container subscriber still exists and is scrolling.
  fakeWindow.scrollY = 20;
  fakeWindow.dispatchScroll();
  assert.equal(document.body.style.pointerEvents, 'none');
  unregisterScrollListener(windowInstance, fakeWindow);
  assert.equal(document.body.style.pointerEvents, 'auto', 'immediate restore on last window unsubscribe');
  assert.equal(fakeWindow.listenerCount, 0);
  assert.equal(hostB.listenerCount, 1, 'container subscription untouched');

  unregisterScrollListener(containerInstance, hostB);
  global.window = savedWindow;
  global.document = savedDocument;
});

test('re-registering a host after teardown gets a fresh listener and timer', async () => {
  const host = createHost('A');
  const first = createInstance(host, 100);

  registerScrollListener(first, host);
  scrollHost(first);
  unregisterScrollListener(first, host);
  await sleep(180);
  assert.equal(first.resetEvents.length, 0);
  assert.equal(host.listenerCount, 0);

  const second = createInstance(host, 100);
  registerScrollListener(second, host);
  assert.equal(host.listenerCount, 1);
  scrollHost(second);
  assert.equal(second.state.isScrolling, true);
  await sleep(180);
  assert.equal(second.state.isScrolling, false);
  assert.equal(second.resetEvents.length, 1);

  unregisterScrollListener(second, host);
});
