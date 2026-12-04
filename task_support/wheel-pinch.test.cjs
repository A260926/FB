const test = require('node:test');
const assert = require('node:assert/strict');
const { load } = require('./runtime.cjs');

// controlled clock: timers only run when advanced explicitly
function createClock() {
  let now = 0;
  let seq = 0;
  const timers = new Map();
  return {
    setTimeout(fn, delay) { const id = ++seq; timers.set(id, { fn, at: now + (delay || 0) }); return id; },
    clearTimeout(id) { timers.delete(id); },
    pending() { return timers.size; },
    advance(ms) {
      const until = now + ms;
      for (;;) {
        let nextId = 0; let nextAt = Infinity; let nextFn = null;
        for (const [id, t] of timers) {
          if (t.at <= until && (t.at < nextAt || (t.at === nextAt && id < nextId))) {
            nextId = id; nextAt = t.at; nextFn = t.fn;
          }
        }
        if (!nextFn) break;
        timers.delete(nextId);
        now = nextAt;
        nextFn();
      }
      now = until;
    },
  };
}

function approx(actual, expected) {
  assert.ok(Math.abs(actual - expected) < 1e-9, `expected ${actual} to be approximately ${expected}`);
}

const types = events => events.map(e => e.type);

// center objects are created inside the vm realm, so compare fields instead of deep equality
function assertCenter(e, x, y) {
  assert.equal(e.center.x, x);
  assert.equal(e.center.y, y);
}

function makeWheel(element, props = {}) {
  const e = {
    type: 'wheel', ctrlKey: true, cancelable: true, deltaY: -30, deltaMode: 0,
    clientX: 10, clientY: 20, target: element, defaultPrevented: false,
    preventDefault() { this.defaultPrevented = true; },
    ...props,
  };
  element.dispatchEvent(e);
  return e;
}

// a manager on the real production entry, driven by the controlled clock
function setup(managerOptions = {}) {
  const clock = createClock();
  const env = load(clock);
  const { Hammer: H, element } = env;
  const m = new H.Manager(element, { wheelPinch: true, ...managerOptions });
  const events = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel', e => events.push(e));
  const wheel = props => makeWheel(element, props);
  return { ...env, H, m, events, clock, wheel };
}

test('wheelPinch is off by default: ctrl+wheel is left to the page', () => {
  const clock = createClock();
  const { Hammer: H, element } = load(clock);
  const m = new H.Manager(element, {});
  const events = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel', e => events.push(e.type));
  const e = makeWheel(element);
  clock.advance(1000);
  assert.deepEqual(events, []);
  assert.equal(e.defaultPrevented, false);
  assert.equal(element.listeners.has('wheel'), false);
  m.destroy();
});

test('only cancelable ctrl+wheel samples with a nonzero deltaY are consumed', () => {
  const { m, events, clock, wheel } = setup();
  const plain = wheel({ ctrlKey: false });
  const uncancelable = wheel({ cancelable: false });
  const zero = wheel({ deltaY: 0 });
  clock.advance(1000);
  assert.deepEqual(types(events), []);
  assert.equal(plain.defaultPrevented, false);
  assert.equal(uncancelable.defaultPrevented, false);
  assert.equal(zero.defaultPrevented, false);

  const good = wheel({});
  assert.equal(good.defaultPrevented, true);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout']);
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  m.destroy();
});

test('deltaMode pixel: scale accumulates by exp(-px/300), pointerType and center set', () => {
  const { m, events, clock, wheel } = setup();
  wheel({ deltaY: -30, deltaMode: 0, clientX: 10, clientY: 20 });
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  for (const e of events) {
    assert.equal(e.pointerType, 'wheel');
    assertCenter(e, 10, 20);
    approx(e.scale, Math.exp(0.1));
  }
  m.destroy();
});

test('deltaMode line: one line converts to 16px', () => {
  const { m, events, clock, wheel } = setup();
  wheel({ deltaY: 2, deltaMode: 1 }); // +32px shrinks the scale -> pinchin
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchin', 'pinchend']);
  for (const e of events) approx(e.scale, Math.exp(-32 / 300));
  m.destroy();
});

test('deltaMode page: one page converts to the input target clientHeight', () => {
  const { m, events, clock, wheel, element } = setup();
  assert.equal(element.clientHeight, 600);
  wheel({ deltaY: -0.5, deltaMode: 2 }); // -300px -> scale e
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  for (const e of events) approx(e.scale, Math.E);
  m.destroy();
});

test('consecutive samples form one session and the center follows each sample', () => {
  const { m, events, clock, wheel } = setup();
  wheel({ deltaY: -30, clientX: 10, clientY: 20 });
  wheel({ deltaY: -30, clientX: 110, clientY: 220 });
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinch', 'pinchout', 'pinchend']);
  assertCenter(events[0], 10, 20);
  approx(events[0].scale, Math.exp(0.1));
  assertCenter(events[3], 110, 220);
  approx(events[3].scale, Math.exp(0.2));
  // pinchend reports the last sample's scale and center
  assertCenter(events[5], 110, 220);
  approx(events[5].scale, Math.exp(0.2));
  m.destroy();
});

test('pinchend fires once after 120ms of silence and each sample resets the timer', () => {
  const { m, events, clock, wheel } = setup();
  wheel({ deltaY: -10 });
  clock.advance(100);
  wheel({ deltaY: -10 }); // same session, silence timer restarts here
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinch', 'pinchout']);
  clock.advance(119);
  assert.equal(types(events).filter(t => t === 'pinchend').length, 0);
  clock.advance(1);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinch', 'pinchout', 'pinchend']);
  clock.advance(500);
  assert.equal(types(events).filter(t => t === 'pinchend').length, 1);
  assert.equal(clock.pending(), 0);

  wheel({ deltaY: -10 }); // the session ended, so the next sample starts fresh from scale 1
  assert.deepEqual(types(events).slice(-3), ['pinchstart', 'pinch', 'pinchout']);
  approx(events[events.length - 1].scale, Math.exp(10 / 300));
  m.destroy();
});

test('real contact preempts the wheel session, then the wheel starts from scale 1', () => {
  const clock = createClock();
  const env = load(clock);
  const { Hammer: H, element, pointer } = env;
  const m = new H.Manager(element, {
    inputClass: H.PointerEventInput,
    wheelPinch: true,
    recognizers: [[H.Pan, { threshold: 1 }]],
  });
  const log = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel panstart panend', e => log.push(e));
  const wheel = props => makeWheel(element, props);

  wheel({ deltaY: -30, clientX: 10, clientY: 20 }); // wheel session at scale exp(0.1)
  pointer('pointerdown', 1, 5, 5); // real contact starts -> pinchcancel first
  pointer('pointermove', 1, 30, 5); // ... then the touch is processed normally
  const during = wheel({ deltaY: -30 }); // ignored while a contact is down
  pointer('pointerup', 1, 30, 5);
  clock.advance(1000);

  const t = types(log);
  assert.deepEqual(t, ['pinchstart', 'pinch', 'pinchout', 'pinchcancel', 'panstart', 'panend']);
  assert.ok(t.indexOf('pinchcancel') < t.indexOf('panstart'));
  const cancel = log[3];
  assert.equal(cancel.pointerType, 'wheel');
  approx(cancel.scale, Math.exp(0.1)); // last scale and center of the wheel session
  assertCenter(cancel, 10, 20);
  assert.equal(during.defaultPrevented, false); // page default behavior untouched

  wheel({ deltaY: -30, clientX: 1, clientY: 2 }); // fresh session from scale 1
  assert.deepEqual(types(log).slice(-3), ['pinchstart', 'pinch', 'pinchout']);
  approx(log[log.length - 1].scale, Math.exp(0.1));
  assertCenter(log[log.length - 1], 1, 2);
  m.destroy();
});

test('wheel is ignored until every real contact has ended', () => {
  const clock = createClock();
  const env = load(clock);
  const { Hammer: H, element, pointer } = env;
  const m = new H.Manager(element, { inputClass: H.PointerEventInput, wheelPinch: true });
  const events = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel', e => events.push(e));
  const wheel = props => makeWheel(element, props);

  pointer('pointerdown', 1, 0, 0);
  pointer('pointerdown', 2, 20, 0);
  const w1 = wheel({});
  pointer('pointerup', 2, 20, 0); // one contact is still down
  const w2 = wheel({});
  pointer('pointerup', 1, 0, 0); // all contacts ended
  const w3 = wheel({});
  clock.advance(120);

  assert.equal(w1.defaultPrevented, false);
  assert.equal(w2.defaultPrevented, false);
  assert.equal(w3.defaultPrevented, true);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  m.destroy();
});

test('toggling wheelPinch during a real touch keeps the wheel suspended', () => {
  const clock = createClock();
  const env = load(clock);
  const { Hammer: H, element, pointer } = env;
  const m = new H.Manager(element, { inputClass: H.PointerEventInput, wheelPinch: true });
  const events = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel', e => events.push(e.type));

  pointer('pointerdown', 1, 5, 5); // real contact starts, no wheel session yet
  m.set({ wheelPinch: false });
  m.set({ wheelPinch: true }); // re-attached while the contact is still down
  const w = makeWheel(element);
  assert.equal(w.defaultPrevented, false);
  assert.deepEqual(events, []);
  pointer('pointerup', 1, 5, 5);
  makeWheel(element);
  clock.advance(120);
  assert.deepEqual(events, ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  m.destroy();
});

test('disabling wheelPinch inside pinchstart cancels once and drops the sample', () => {
  const { m, events, clock, wheel, element } = setup();
  m.on('pinchstart', () => m.set({ wheelPinch: false }));
  wheel({ deltaY: -30 });
  assert.deepEqual(types(events), ['pinchstart', 'pinchcancel']);
  clock.advance(1000); // timer is gone, no pinchend
  assert.deepEqual(types(events), ['pinchstart', 'pinchcancel']);
  assert.equal(clock.pending(), 0);
  wheel({ deltaY: -30 }); // listener is gone too
  assert.deepEqual(types(events), ['pinchstart', 'pinchcancel']);
  assert.equal((element.listeners.get('wheel') || []).length, 0);
  m.destroy();
});

test('disabling the manager inside pinch cancels once and re-enabling re-attaches', () => {
  const { m, events, clock, wheel } = setup();
  let disableOnPinch = true;
  m.on('pinch', () => { if (disableOnPinch) { disableOnPinch = false; m.set({ enable: false }); } });
  wheel({ deltaY: -30 });
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchcancel']);
  clock.advance(1000);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchcancel']);
  assert.equal(clock.pending(), 0);
  wheel({ deltaY: -30 }); // disabled manager ignores the wheel
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchcancel']);

  m.set({ enable: true });
  wheel({ deltaY: -30 });
  clock.advance(120);
  assert.deepEqual(types(events), ['pinchstart', 'pinch', 'pinchcancel', 'pinchstart', 'pinch', 'pinchout', 'pinchend']);
  m.destroy();
});

test('destroying the manager inside a handler stops the session silently', () => {
  const { m, events, clock, wheel, element, win } = setup();
  m.on('pinchstart', () => m.destroy());
  wheel({ deltaY: -30 });
  assert.deepEqual(types(events), ['pinchstart']); // no pinchcancel, no pinch
  clock.advance(1000);
  assert.deepEqual(types(events), ['pinchstart']); // no pinchend either
  assert.equal(clock.pending(), 0);
  assert.equal((element.listeners.get('wheel') || []).length, 0);
  assert.equal([...win.listeners.values()].reduce((n, a) => n + a.length, 0), 0);
});

test('starting a real touch inside pinchstart preempts the rest of the sample', () => {
  const clock = createClock();
  const env = load(clock);
  const { Hammer: H, element, pointer } = env;
  const m = new H.Manager(element, { inputClass: H.PointerEventInput, wheelPinch: true });
  const events = [];
  m.on('pinchstart pinch pinchin pinchout pinchend pinchcancel', e => events.push(e));
  let startTouch = true; // only the first pinchstart starts a real touch
  m.on('pinchstart', () => { if (startTouch) { startTouch = false; pointer('pointerdown', 1, 5, 5); } });
  const wheel = props => makeWheel(element, props);

  wheel({ deltaY: -30, clientX: 10, clientY: 20 });
  assert.deepEqual(types(events), ['pinchstart', 'pinchcancel']);
  approx(events[1].scale, Math.exp(0.1));
  assertCenter(events[1], 10, 20);
  clock.advance(1000);
  assert.deepEqual(types(events), ['pinchstart', 'pinchcancel']);

  const during = wheel({}); // contact is still down
  assert.equal(during.defaultPrevented, false);
  pointer('pointerup', 1, 5, 5);
  wheel({}); // and now the wheel works again, from scale 1
  assert.deepEqual(types(events).slice(-3), ['pinchstart', 'pinch', 'pinchout']);
  m.destroy();
});

test('wheel pinch does not depend on the touch Pinch recognizer enable or threshold', () => {
  // no recognizers at all
  const bare = setup({ recognizers: [] });
  bare.wheel({ deltaY: -30 });
  bare.clock.advance(120);
  assert.deepEqual(types(bare.events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  bare.m.destroy();

  // a disabled, high-threshold touch Pinch recognizer changes nothing
  const s = setup();
  s.m.add(new s.H.Pinch({ enable: false, threshold: 99 }));
  s.wheel({ deltaY: -30 });
  s.clock.advance(120);
  assert.deepEqual(types(s.events), ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  s.m.destroy();
});

test('wheel samples never trigger pan, tap, press or rotate', () => {
  const clock = createClock();
  const { Hammer: H, element } = load(clock);
  const mc = new H(element, { wheelPinch: true }); // full default recognizer preset
  const seen = [];
  mc.on('pan panstart panmove panend tap press pressup rotate rotatestart ' +
      'pinchstart pinch pinchin pinchout pinchend', e => seen.push(e.type));
  makeWheel(element, { deltaY: -30 });
  makeWheel(element, { deltaY: 20 });
  clock.advance(1000);
  assert.deepEqual(seen, ['pinchstart', 'pinch', 'pinchout', 'pinch', 'pinchin', 'pinchend']);
  mc.destroy();
});

test('wheelPinch can be turned on at runtime with set()', () => {
  const clock = createClock();
  const { Hammer: H, element } = load(clock);
  const m = new H.Manager(element, {});
  const events = [];
  m.on('pinchstart pinch pinchout pinchend', e => events.push(e.type));
  makeWheel(element);
  assert.deepEqual(events, []);
  m.set({ wheelPinch: true });
  makeWheel(element);
  clock.advance(120);
  assert.deepEqual(events, ['pinchstart', 'pinch', 'pinchout', 'pinchend']);
  m.destroy();
});

test('managers are isolated from each other', () => {
  const clock = createClock();
  const { Hammer: H, doc } = load(clock);
  const el1 = doc.createElement('div');
  const el2 = doc.createElement('div');
  const m1 = new H.Manager(el1, { wheelPinch: true });
  const m2 = new H.Manager(el2, { wheelPinch: true });
  const m3 = new H.Manager(el1, {}); // same element, wheelPinch off
  const log1 = []; const log2 = []; const log3 = [];
  m1.on('pinchstart pinch pinchout', e => log1.push(e.type));
  m2.on('pinchstart pinch pinchout', e => log2.push(e.type));
  m3.on('pinchstart pinch pinchout', e => log3.push(e.type));

  makeWheel(el1);
  assert.deepEqual(log1, ['pinchstart', 'pinch', 'pinchout']);
  assert.deepEqual(log2, []);
  assert.deepEqual(log3, []);

  makeWheel(el2);
  assert.deepEqual(log2, ['pinchstart', 'pinch', 'pinchout']);
  assert.deepEqual(log1, ['pinchstart', 'pinch', 'pinchout']);
  m1.destroy(); m2.destroy(); m3.destroy();
});
