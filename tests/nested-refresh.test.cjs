'use strict';

const assert = require('node:assert/strict');
const { describe, it } = require('node:test');
const path = require('node:path');
const { JSDOM } = require('../task_support/node_modules/jsdom');
const { buildSync } = require('../task_support/node_modules/esbuild');

const bundle = buildSync({
  entryPoints: [path.join(__dirname, '..', 'src', 'lib', 'index.js')],
  bundle: true,
  write: false,
  format: 'iife',
  globalName: 'PTRModule',
  platform: 'browser',
}).outputFiles[0].text;

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

async function until(fn) {
  for (let i = 0; i < 200; i += 1) {
    if (fn()) return;
    await wait(10);
  }
  throw new Error('timed out waiting for condition');
}

const HTML = `
  <div id="outer">
    <h1 id="outer-title">Article</h1>
    <div id="inner">
      <div id="inner-scroll">
        <p id="inner-item">Annotation</p>
      </div>
    </div>
    <p id="outer-item">More article text</p>
  </div>
`;

function createDom(pointerMode) {
  const dom = new JSDOM(HTML, { runScripts: 'outside-only' });
  const w = dom.window;

  if (pointerMode) {
    // jsdom has no PointerEvent: install a minimal one before the bundle runs
    class PointerEvent extends w.MouseEvent {
      constructor(type, init = {}) {
        super(type, init);
        this.pointerId = init.pointerId;
        this.pointerType = init.pointerType || 'touch';
      }
    }
    w.PointerEvent = PointerEvent;
  }

  w.eval(bundle);
  const doc = w.document;
  const innerScroll = doc.getElementById('inner-scroll');
  // jsdom does not lay things out, but it keeps inline overflow/scrollTop
  innerScroll.style.overflowY = 'auto';
  innerScroll.style.height = '120px';

  const ptr = w.PTRModule.default;
  if (pointerMode) ptr.setPointerEventsMode(true);

  return {
    w, doc, ptr,
    inner: doc.getElementById('inner'),
    innerScroll,
    outer: doc.getElementById('outer'),
  };
}

function touch(w, el, type, y, identifier = 1) {
  const point = { identifier, target: el, screenY: y, clientY: y };
  const init = {
    bubbles: true,
    cancelable: true,
    changedTouches: [point],
    touches: type === 'touchend' || type === 'touchcancel' ? [] : [point],
  };
  const ev = new w.TouchEvent(type, init);
  el.dispatchEvent(ev);
  return ev;
}

function pointer(w, el, type, y, pointerId = 1) {
  const ev = new w.PointerEvent(type, {
    bubbles: true,
    cancelable: true,
    pointerId,
    screenY: y,
    clientY: y,
  });
  el.dispatchEvent(ev);
  return ev;
}

// full pull gesture; targets the given element and drives the chosen mode
function gesture(w, el, mode, {
  start = 100, moves = [140, 200, 260], end = 260, id = 1,
} = {}) {
  const fire = mode === 'pointer' ? pointer : touch;
  fire(w, el, mode === 'pointer' ? 'pointerdown' : 'touchstart', start, id);
  moves.forEach(y => fire(w, el, mode === 'pointer' ? 'pointermove' : 'touchmove', y, id));
  if (end !== null) fire(w, el, mode === 'pointer' ? 'pointerup' : 'touchend', end, id);
}

function setupAreas(env, { order = ['outer', 'inner'], onRefresh, innerShould } = {}) {
  const { ptr, inner, outer } = env;
  const calls = { inner: 0, outer: 0 };
  const configs = {
    outer: {
      mainElement: outer,
      triggerElement: outer,
      refreshTimeout: 10,
      shouldPullToRefresh: () => outer.scrollTop === 0,
      onRefresh: (...args) => { calls.outer += 1; return onRefresh('outer', ...args); },
    },
    inner: {
      mainElement: inner,
      triggerElement: inner,
      refreshTimeout: 10,
      shouldPullToRefresh: innerShould || (() => inner.scrollTop === 0),
      onRefresh: (...args) => { calls.inner += 1; return onRefresh('inner', ...args); },
    },
  };

  const handlers = {};
  order.forEach((name) => { handlers[name] = ptr.init(configs[name]); });
  return { handlers, calls };
}

const manualPromise = () => {
  const api = {};
  api.promise = new Promise((resolve, reject) => {
    api.resolve = resolve;
    api.reject = reject;
  });
  return api;
};

describe('nested pull-to-refresh: touch events', () => {
  it('picks the innermost area regardless of registration order', async () => {
    for (const order of [['outer', 'inner'], ['inner', 'outer']]) {
      const env = createDom(false);
      try {
        const { handlers } = setupAreas(env, { order, onRefresh: () => {} });
        const { w, doc } = env;

        touch(w, doc.getElementById('inner-item'), 'touchstart', 100);
        touch(w, doc.getElementById('inner-item'), 'touchmove', 180);

        assert.ok(handlers.inner.ptrElement, 'inner indicator must mount');
        assert.ok(handlers.inner.ptrElement.classList.contains('ptr--pull'));
        assert.equal(handlers.outer.ptrElement, null, 'outer area must stay untouched');

        touch(w, doc.getElementById('inner-item'), 'touchend', 120);
      } finally {
        env.w.close();
      }
    }
  });

  it('routes a gesture starting outside the inner area to the outer area', async () => {
    const env = createDom(false);
    try {
      const { handlers } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;

      touch(w, doc.getElementById('outer-item'), 'touchstart', 100);
      touch(w, doc.getElementById('outer-item'), 'touchmove', 200);

      assert.ok(handlers.outer.ptrElement);
      assert.ok(handlers.outer.ptrElement.classList.contains('ptr--pull'));
      assert.equal(handlers.inner.ptrElement, null);

      touch(w, doc.getElementById('outer-item'), 'touchend', 120);
    } finally {
      env.w.close();
    }
  });

  it('leaves the whole gesture to native scroll when shouldPullToRefresh() is false', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, {
        innerShould: () => false,
        onRefresh: () => {},
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100);
      const move = touch(w, item, 'touchmove', 220);

      assert.ok(handlers.inner.ptrElement, 'indicator mounts as in the single-area case');
      assert.equal(handlers.inner.ptrElement.classList.contains('ptr--pull'), false);
      assert.ok(!parseFloat(handlers.inner.ptrElement.style.minHeight), 'no pull height is applied');
      assert.equal(handlers.outer.ptrElement, null, 'the pull must not escape to the outer area');
      assert.equal(move.defaultPrevented, false, 'native scrolling must not be prevented');

      touch(w, item, 'touchend', 220);
      await wait(600);
      assert.equal(handlers.inner.ptrElement, null, 'the idle indicator unmounts by itself');
      assert.equal(calls.inner, 0);
      assert.equal(calls.outer, 0);
    } finally {
      env.w.close();
    }
  });

  it('is blocked by a scrolled overflow container, even if it reaches the top mid-gesture', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, {
        // shouldPull stays true: only the scrollable-ancestor rule can block
        innerShould: () => true,
        onRefresh: () => {},
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');
      env.innerScroll.scrollTop = 40;

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 160);
      assert.equal(handlers.inner.ptrElement.classList.contains('ptr--pull'), false,
        'scrolled container blocks the pull');

      // arriving at the top during the same gesture must not hand over to PTR
      env.innerScroll.scrollTop = 0;
      const lateMove = touch(w, item, 'touchmove', 260);
      assert.equal(handlers.inner.ptrElement.classList.contains('ptr--pull'), false);
      assert.equal(lateMove.defaultPrevented, false);

      touch(w, item, 'touchend', 260);
      assert.equal(calls.inner, 0);

      // a brand new gesture at the top is owned by PTR normally
      gesture(w, item, 'touch', { moves: [140, 200, 260] });
      await until(() => calls.inner === 1);
      assert.equal(calls.inner, 1);
    } finally {
      env.w.close();
    }
  });

  it('keeps ownership on one area until the finger lifts', async () => {
    const env = createDom(false);
    try {
      const { handlers } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 260);
      assert.equal(handlers.inner.state, 'releasing');

      // events keep targeting the same gesture even if the browser retargets
      // the node to an outer-area element
      touch(w, doc.getElementById('outer-item'), 'touchmove', 120);
      assert.equal(handlers.inner.state, 'pulling');
      assert.equal(handlers.outer.ptrElement, null);

      touch(w, doc.getElementById('outer-item'), 'touchend', 120);
    } finally {
      env.w.close();
    }
  });

  it('lets the outer area pull while the inner area is refreshing', async () => {
    const env = createDom(false);
    try {
      const innerRefresh = manualPromise();
      const outerRefresh = manualPromise();
      const { handlers, calls } = setupAreas(env, {
        onRefresh: name => (name === 'inner' ? innerRefresh.promise : outerRefresh.promise),
      });
      const { w, doc } = env;

      gesture(w, doc.getElementById('inner-item'), 'touch');
      await until(() => calls.inner === 1);
      assert.ok(handlers.inner.ptrElement.classList.contains('ptr--refresh'));

      // the inner refresh is still pending: the outer area must work anyway
      gesture(w, doc.getElementById('outer-item'), 'touch');
      await until(() => calls.outer === 1);

      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 2, 'both indicators coexist');
      assert.ok(handlers.outer.ptrElement.classList.contains('ptr--refresh'));
      assert.ok(handlers.inner.ptrElement.classList.contains('ptr--refresh'));

      innerRefresh.resolve();
      await until(() => handlers.inner.ptrElement === null);
      assert.ok(handlers.outer.ptrElement, 'finishing inner must not reset outer');

      outerRefresh.resolve();
      await until(() => handlers.outer.ptrElement === null);
      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 0);
    } finally {
      env.w.close();
    }
  });

  it('never calls onRefresh twice on the same area before it finishes', async () => {
    const env = createDom(false);
    try {
      const pending = manualPromise();
      const { handlers, calls } = setupAreas(env, {
        onRefresh: () => pending.promise,
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      gesture(w, item, 'touch');
      await until(() => calls.inner === 1);

      // another full pull while the first refresh is still in flight
      gesture(w, item, 'touch');
      await wait(40);
      assert.equal(calls.inner, 1);
      assert.equal(handlers.inner.state, 'refreshing');

      pending.resolve();
      await until(() => handlers.inner.ptrElement === null);
    } finally {
      env.w.close();
    }
  });

  it('collapses on a rejected promise and allows a retry', async () => {
    const env = createDom(false);
    try {
      let attempts = 0;
      const { handlers, calls } = setupAreas(env, {
        onRefresh: () => {
          attempts += 1;
          return attempts === 1
            ? Promise.reject(new Error('boom'))
            : Promise.resolve();
        },
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      gesture(w, item, 'touch');
      await until(() => attempts === 1);
      await until(() => handlers.inner.ptrElement === null);
      assert.equal(handlers.inner.state, 'pending');

      gesture(w, item, 'touch');
      await until(() => calls.inner === 2);
      await until(() => handlers.inner.ptrElement === null);
      assert.equal(attempts, 2);
    } finally {
      env.w.close();
    }
  });

  it('collapses on a synchronous throw and allows a retry', async () => {
    const env = createDom(false);
    try {
      let attempts = 0;
      const { handlers } = setupAreas(env, {
        onRefresh: () => {
          attempts += 1;
          if (attempts === 1) throw new Error('boom');
          return Promise.resolve();
        },
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      gesture(w, item, 'touch');
      await until(() => attempts === 1);
      await until(() => handlers.inner.ptrElement === null);

      gesture(w, item, 'touch');
      await until(() => attempts === 2);
      await until(() => handlers.inner.ptrElement === null);
    } finally {
      env.w.close();
    }
  });

  it('finishes only once when callback and promise complete together or repeatedly', async () => {
    const env = createDom(false);
    try {
      let calls = 0;
      let doneCallback;
      const { handlers } = setupAreas(env, {
        onRefresh: (_name, done) => {
          calls += 1;
          doneCallback = done;
          return Promise.resolve();
        },
      });
      const { w, doc } = env;

      gesture(w, doc.getElementById('inner-item'), 'touch');
      await until(() => calls === 1);
      await until(() => handlers.inner.ptrElement === null);

      // late/repeated completions of the same refresh must be no-ops
      doneCallback();
      doneCallback();
      assert.equal(handlers.inner.ptrElement, null);
      assert.equal(calls, 1);
    } finally {
      env.w.close();
    }
  });

  it('cancels the current pull on touchcancel without firing a refresh', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 200);
      assert.equal(handlers.inner.state, 'pulling');

      touch(w, item, 'touchcancel', 200);
      assert.equal(handlers.inner.state, 'pending');
      assert.equal(handlers.inner.ptrElement.style.minHeight, '0px');
      await wait(40);
      assert.equal(calls.inner, 0);

      // the area is usable again immediately
      gesture(w, item, 'touch');
      await until(() => calls.inner === 1);
    } finally {
      env.w.close();
    }
  });

  it('does not disturb a running refresh when touchcancel arrives later', async () => {
    const env = createDom(false);
    try {
      const pending = manualPromise();
      const { handlers, calls } = setupAreas(env, {
        onRefresh: () => pending.promise,
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      gesture(w, item, 'touch');
      await until(() => calls.inner === 1);

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchcancel', 140);
      assert.equal(handlers.inner.state, 'refreshing');
      assert.ok(handlers.inner.ptrElement.classList.contains('ptr--refresh'));

      pending.resolve();
      await until(() => handlers.inner.ptrElement === null);
    } finally {
      env.w.close();
    }
  });

  it('cancels the pull without refresh when a second contact appears', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100, 1);
      touch(w, item, 'touchmove', 220, 1);
      assert.equal(handlers.inner.state, 'releasing');

      touch(w, item, 'touchstart', 100, 2);
      assert.equal(handlers.inner.state, 'pending');
      assert.equal(handlers.inner.ptrElement.style.minHeight, '0px');

      touch(w, item, 'touchend', 220, 1);
      touch(w, item, 'touchend', 100, 2);
      await wait(40);
      assert.equal(calls.inner, 0);

      gesture(w, item, 'touch');
      await until(() => calls.inner === 1);
    } finally {
      env.w.close();
    }
  });

  it('destroy() cancels a pending pull immediately', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 220);
      handlers.inner.destroy();

      assert.equal(handlers.inner.ptrElement, null);
      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 0);

      touch(w, item, 'touchend', 220);
      await wait(40);
      assert.equal(calls.inner, 0);
    } finally {
      env.w.close();
    }
  });

  it('protects a replacement instance from late completions of the destroyed one', async () => {
    const env = createDom(false);
    try {
      const first = manualPromise();
      const { handlers } = setupAreas(env, {
        onRefresh: () => first.promise,
      });
      const { ptr, w, doc, inner } = env;
      const item = doc.getElementById('inner-item');

      gesture(w, item, 'touch');
      await until(() => handlers.inner.state === 'refreshing');
      const oldHandler = handlers.inner;
      oldHandler.destroy();
      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 0);

      // register a brand new instance on the same DOM
      const fresh = ptr.init({
        mainElement: inner,
        triggerElement: inner,
        refreshTimeout: 10,
        shouldPullToRefresh: () => inner.scrollTop === 0,
        onRefresh: () => Promise.resolve(),
      });

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 200);
      assert.ok(fresh.ptrElement, 'new instance mounts its own indicator');

      // the old promise settles late: it must not touch the new instance
      first.resolve();
      await wait(40);
      assert.ok(fresh.ptrElement);
      assert.ok(fresh.ptrElement.classList.contains('ptr--pull'));
      assert.equal(oldHandler.ptrElement, null);

      touch(w, item, 'touchend', 120);
      await wait(60);

      // and the replacement instance works end to end
      gesture(w, item, 'touch');
      await until(() => fresh.ptrElement === null);
    } finally {
      env.w.close();
    }
  });

  it('supports the plain callback completion style', async () => {
    const env = createDom(false);
    try {
      const { ptr, w, doc, inner, outer } = env;
      let finishOuter;
      let calls = 0;
      const handler = ptr.init({
        mainElement: outer,
        triggerElement: outer,
        refreshTimeout: 10,
        shouldPullToRefresh: () => outer.scrollTop === 0,
        // a declared parameter keeps onRefresh.length === 1, the callback contract
        onRefresh(done) {
          calls += 1;
          finishOuter = done;
        },
      });
      // an inner area must not get in the way of the outer gesture
      ptr.init({
        mainElement: inner,
        triggerElement: inner,
        refreshTimeout: 10,
        shouldPullToRefresh: () => inner.scrollTop === 0,
        onRefresh: () => {},
      });

      gesture(w, doc.getElementById('outer-item'), 'touch');
      await until(() => calls === 1);
      assert.equal(handler.state, 'refreshing');
      assert.ok(handler.ptrElement.classList.contains('ptr--refresh'));

      finishOuter();
      await until(() => handler.ptrElement === null);
      assert.equal(handler.state, 'pending');
    } finally {
      env.w.close();
    }
  });

  it('keeps a blocked gesture away from the outer area even with no inner scroll', async () => {
    const env = createDom(false);
    try {
      const { handlers, calls } = setupAreas(env, {
        innerShould: () => false,
        onRefresh: () => {},
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');
      env.innerScroll.scrollTop = 0;

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 260);
      touch(w, item, 'touchend', 260);
      await wait(600);

      assert.equal(handlers.outer.ptrElement, null, 'the gesture must never refresh the outer area');
      assert.equal(calls.inner, 0);
      assert.equal(calls.outer, 0);
    } finally {
      env.w.close();
    }
  });

  it('still supports non-nested sibling areas with independent gestures', async () => {
    const dom = new JSDOM(`
      <div id="a"><p id="a-item">A</p></div>
      <div id="b"><p id="b-item">B</p></div>
    `, { runScripts: 'outside-only' });
    const w = dom.window;
    try {
      w.eval(bundle);
      const doc = w.document;
      const counts = { a: 0, b: 0 };
      const a = w.PTRModule.default.init({
        mainElement: '#a', triggerElement: '#a', refreshTimeout: 10,
        onRefresh: () => { counts.a += 1; },
      });
      const b = w.PTRModule.default.init({
        mainElement: '#b', triggerElement: '#b', refreshTimeout: 10,
        onRefresh: () => { counts.b += 1; },
      });

      gesture(w, doc.getElementById('a-item'), 'touch');
      await until(() => counts.a === 1);
      assert.equal(counts.b, 0);
      await until(() => a.ptrElement === null);

      gesture(w, doc.getElementById('b-item'), 'touch');
      await until(() => counts.b === 1);
      await until(() => b.ptrElement === null);
      assert.equal(counts.a, 1);
    } finally {
      w.close();
    }
  });

  it('destroyAll() removes every area and stops listening', async () => {
    const env = createDom(false);
    try {
      const { handlers } = setupAreas(env, { onRefresh: () => {} });
      const { ptr, w, doc } = env;
      const item = doc.getElementById('inner-item');

      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 220);
      assert.ok(handlers.inner.ptrElement);

      ptr.destroyAll();

      assert.equal(handlers.inner.ptrElement, null);
      assert.equal(handlers.outer.ptrElement, null);
      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 0);

      // no area answers any further gesture
      touch(w, item, 'touchstart', 100);
      touch(w, item, 'touchmove', 260);
      touch(w, item, 'touchend', 260);
      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 0);

      // a freshly registered instance after destroyAll() works again
      let rebornCalls = 0;
      const reborn = ptr.init({
        mainElement: env.inner,
        triggerElement: env.inner,
        refreshTimeout: 10,
        shouldPullToRefresh: () => true,
        onRefresh: () => { rebornCalls += 1; },
      });
      gesture(w, item, 'touch');
      await until(() => rebornCalls === 1);
      await until(() => reborn.ptrElement === null);
    } finally {
      env.w.close();
    }
  });
});

describe('nested pull-to-refresh: pointer events', () => {
  it('picks the innermost area regardless of registration order', async () => {
    for (const order of [['outer', 'inner'], ['inner', 'outer']]) {
      const env = createDom(true);
      try {
        const { handlers } = setupAreas(env, { order, onRefresh: () => {} });
        const { w, doc } = env;

        pointer(w, doc.getElementById('inner-item'), 'pointerdown', 100);
        pointer(w, doc.getElementById('inner-item'), 'pointermove', 200);

        assert.ok(handlers.inner.ptrElement);
        assert.ok(handlers.inner.ptrElement.classList.contains('ptr--pull'));
        assert.equal(handlers.outer.ptrElement, null);

        pointer(w, doc.getElementById('inner-item'), 'pointerup', 120);
      } finally {
        env.w.close();
      }
    }
  });

  it('is blocked by a scrolled overflow container', async () => {
    const env = createDom(true);
    try {
      const { handlers, calls } = setupAreas(env, {
        innerShould: () => true,
        onRefresh: () => {},
      });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');
      env.innerScroll.scrollTop = 40;

      pointer(w, item, 'pointerdown', 100);
      const move = pointer(w, item, 'pointermove', 240);
      assert.equal(handlers.inner.ptrElement.classList.contains('ptr--pull'), false);
      assert.equal(move.defaultPrevented, false);
      pointer(w, item, 'pointerup', 240);
      await wait(600);
      assert.equal(handlers.inner.ptrElement, null);
      assert.equal(calls.inner, 0);
    } finally {
      env.w.close();
    }
  });

  it('runs a full inner refresh cycle and resets independently of the outer area', async () => {
    const env = createDom(true);
    try {
      const pending = manualPromise();
      const { handlers, calls } = setupAreas(env, {
        onRefresh: name => (name === 'inner' ? pending.promise : Promise.resolve()),
      });
      const { w, doc } = env;

      gesture(w, doc.getElementById('inner-item'), 'pointer');
      await until(() => calls.inner === 1);
      assert.equal(handlers.inner.ptrElement.style.minHeight, '50px');
      assert.equal(handlers.outer.ptrElement, null);

      pending.resolve();
      await until(() => handlers.inner.ptrElement === null);
    } finally {
      env.w.close();
    }
  });

  it('cancels the pull on pointercancel without firing a refresh', async () => {
    const env = createDom(true);
    try {
      const { handlers, calls } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      pointer(w, item, 'pointerdown', 100);
      pointer(w, item, 'pointermove', 180);
      assert.equal(handlers.inner.state, 'pulling');

      pointer(w, item, 'pointercancel', 180);
      assert.equal(handlers.inner.state, 'pending');
      await wait(40);
      assert.equal(calls.inner, 0);

      gesture(w, item, 'pointer');
      await until(() => calls.inner === 1);
    } finally {
      env.w.close();
    }
  });

  it('cancels the pull when a second pointer appears, without firing a refresh', async () => {
    const env = createDom(true);
    try {
      const { handlers, calls } = setupAreas(env, { onRefresh: () => {} });
      const { w, doc } = env;
      const item = doc.getElementById('inner-item');

      pointer(w, item, 'pointerdown', 100, 1);
      pointer(w, item, 'pointermove', 220, 1);
      assert.equal(handlers.inner.state, 'releasing');

      pointer(w, item, 'pointerdown', 100, 2);
      assert.equal(handlers.inner.state, 'pending');
      assert.ok(!parseFloat(handlers.inner.ptrElement.style.minHeight));

      pointer(w, item, 'pointerup', 220, 1);
      pointer(w, item, 'pointerup', 100, 2);
      await wait(600);
      assert.equal(calls.inner, 0);

      gesture(w, item, 'pointer');
      await until(() => calls.inner === 1);
    } finally {
      env.w.close();
    }
  });

  it('lets the outer area pull while the inner area is refreshing', async () => {
    const env = createDom(true);
    try {
      const innerRefresh = manualPromise();
      const outerRefresh = manualPromise();
      const { handlers, calls } = setupAreas(env, {
        onRefresh: name => (name === 'inner' ? innerRefresh.promise : outerRefresh.promise),
      });
      const { w, doc } = env;

      gesture(w, doc.getElementById('inner-item'), 'pointer');
      await until(() => calls.inner === 1);
      gesture(w, doc.getElementById('outer-item'), 'pointer');
      await until(() => calls.outer === 1);

      assert.equal(doc.querySelectorAll('.ptr--ptr').length, 2);
      innerRefresh.resolve();
      await until(() => handlers.inner.ptrElement === null);
      assert.ok(handlers.outer.ptrElement, 'finishing inner must not reset outer');

      outerRefresh.resolve();
      await until(() => handlers.outer.ptrElement === null);
    } finally {
      env.w.close();
    }
  });
});
