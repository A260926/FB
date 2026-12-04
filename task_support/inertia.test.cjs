const test = require('node:test');
const assert = require('node:assert/strict');
const { load } = require('./runtime.cjs');
const {
    getInertiaVelocity,
    createInertiaAxis,
    evaluateInertiaAxis,
    normalizeInertiaOptions,
} = require('./build/Inertia.js');

// ---------------------------------------------------------------------------
// Deterministic local harness: a DOM-shaped Target window with a controllable
// monotonic clock and a manually driven requestAnimationFrame queue. All
// gesture computation still runs inside the production Gesto build.
// ---------------------------------------------------------------------------

const INERTIA_CONFIG = {
    bounds: { left: -100, right: 100, top: -60, bottom: 60 },
    deceleration: 0.01,
};

function snapshot(e) {
    const out = {};
    for (const key of [
        'reason', 'deltaX', 'deltaY', 'distX', 'distY',
        'velocityX', 'velocityY', 'scale', 'distance', 'angle',
        'isDrag', 'isPinch', 'isFirstDrag', 'isDouble', 'deceleration',
    ]) {
        if (key in e) {
            out[key] = e[key];
        }
    }
    if ('bounds' in e) {
        out.bounds = { ...e.bounds };
    }
    return out;
}

function createHarness(gestoOptions = {}) {
    const loaded = load();
    const { Gesto, win, element, touch } = loaded;
    const events = [];

    let clock = 0;
    let frameCallback = null;
    let rafSeq = 0;

    // Monotonic clock seam (production code uses window.performance.now when
    // available, otherwise Date.now).
    win.performance = { now: () => clock };
    // Manual frame scheduler seam: exactly one pending frame per session.
    win.requestAnimationFrame = (cb) => {
        frameCallback = cb;
        return ++rafSeq;
    };
    win.cancelAnimationFrame = () => {
        frameCallback = null;
    };

    const g = new Gesto(element, {
        container: win,
        events: ['touch'],
        ...gestoOptions,
    });

    for (const name of [
        'dragStart', 'drag', 'dragEnd',
        'pinchStart', 'pinch', 'pinchEnd',
        'inertiaStart', 'inertia', 'inertiaEnd',
    ]) {
        g.on(name, (e) => events.push({ type: name, ...snapshot(e) }));
    }

    const harness = {
        Gesto, win, element, touch, events, g,
        setClock(t) { clock = t; },
        get clock() { return clock; },
        pendingFrame() { return frameCallback; },
        /** Run the currently scheduled frame at absolute monotonic time `t`. */
        frame(t) {
            clock = t;
            const cb = frameCallback;
            frameCallback = null;
            if (typeof cb === 'function') {
                cb(t);
            }
            return typeof cb === 'function';
        },
        /** Run the scheduled frame at `sessionStart + elapsed`. */
        frameElapsed(sessionStart, elapsed) {
            return this.frame(sessionStart + elapsed);
        },
        inertiaEvents() {
            return events.filter((e) => e.type === 'inertia');
        },
        inertiaEnds() {
            return events.filter((e) => e.type === 'inertiaEnd');
        },
    };

    return harness;
}

function near(actual, expected, eps = 1e-8) {
    return typeof actual === 'number'
        && Number.isFinite(actual)
        && Math.abs(actual - expected) <= eps;
}

function assertPair(actual, expected, eps = 1e-8, label = 'pair') {
    assert.ok(
        near(actual[0], expected[0], eps) && near(actual[1], expected[1], eps),
        `${label}: got (${actual[0]}, ${actual[1]}), expected (~${expected[0]}, ~${expected[1]})`,
    );
}

/**
 * Standard single-finger flick whose last 80ms samples yield
 * velocity (1, 0.6) px/ms and release position (70, 42) in dist space.
 * Timeline (ms on the fake clock):
 *   0   touchstart at (0, 0)
 *   20  touchmove  at (0, 0)
 *   60  touchmove  at (40, 24)
 *   90  touchmove  at (70, 42)   <- newest sample, 10ms before release
 *   100 touchend   at (70, 42)    <- release time / inertia start clock
 */
function runStandardFlick(h, endType = 'touchend') {
    h.setClock(0);
    h.touch('touchstart', [[1, 0, 0]]);
    h.setClock(20);
    h.touch('touchmove', [[1, 0, 0]]);
    h.setClock(60);
    h.touch('touchmove', [[1, 40, 24]]);
    h.setClock(90);
    h.touch('touchmove', [[1, 70, 42]]);
    h.setClock(100);
    h.touch(endType, [], [[1, 70, 42]]);
    return { releaseTime: 100, start: { x: 70, y: 42 }, velocity: { x: 1, y: 0.6 } };
}

function mouseDispatch(h, type, x, y, target = h.win) {
    const e = {
        type,
        clientX: x,
        clientY: y,
        which: 1,
        button: 0,
        target: h.element,
        cancelable: true,
        defaultPrevented: false,
        preventDefault() { this.defaultPrevented = true; },
    };
    target.dispatchEvent(e);
    return e;
}

// ---------------------------------------------------------------------------
// Pure math / option contract
// ---------------------------------------------------------------------------

test('inertia pure helpers: 80ms velocity window and analytic axes', () => {
    const samples = [
        { t: 20, x: 0, y: 0 },
        { t: 60, x: 40, y: 24 },
        { t: 90, x: 70, y: 42 },
    ];
    assert.deepEqual(getInertiaVelocity(samples, 100), { velocityX: 1, velocityY: 0.6 });

    // Window selection uses the oldest/newest samples inside the 80ms window.
    assert.deepEqual(
        getInertiaVelocity([
            { t: 0, x: 0, y: 0 },
            { t: 70, x: 70, y: 0 },
            { t: 90, x: 90, y: 0 },
        ], 100),
        { velocityX: 1, velocityY: 0 },
    );
    // Newest sample older than 80ms from release -> no velocity.
    assert.equal(
        getInertiaVelocity([{ t: 0, x: 0, y: 0 }, { t: 10, x: 10, y: 0 }], 100),
        null,
    );
    // Fewer than two distinct-time samples -> no velocity.
    assert.equal(getInertiaVelocity([{ t: 5, x: 0, y: 0 }], 10), null);
    assert.equal(
        getInertiaVelocity([{ t: 5, x: 0, y: 0 }, { t: 5, x: 9, y: 9 }], 10),
        null,
    );

    // Axis reaching a bound clamps exactly at the hit time and stays there.
    const axis = createInertiaAxis(140, 2, 0.01, -200, 200);
    assert.ok(axis.tEnd < 40);
    assert.equal(axis.end, 200);
    assert.equal(evaluateInertiaAxis(axis, 500).pos, 200);
    assert.equal(evaluateInertiaAxis(axis, 500).velocity, 0);
    assert.equal(evaluateInertiaAxis(axis, 500).done, true);

    // Axis that never reaches the bound settles at the zero-velocity rest point.
    const free = createInertiaAxis(70, 1, 0.01, -1000, 1000);
    assert.ok(near(free.tEnd, 100));
    assert.ok(near(free.end, 120));
    const at80 = evaluateInertiaAxis(free, 80);
    assert.ok(near(at80.pos, 118));
    assert.ok(near(at80.velocity, 0.2));
    assert.equal(at80.done, false);

    // Invalid configuration disables inertia.
    assert.equal(normalizeInertiaOptions(undefined), null);
    assert.equal(normalizeInertiaOptions({ deceleration: 0 }), null);
    assert.equal(normalizeInertiaOptions({ deceleration: Number.POSITIVE_INFINITY }), null);
    assert.equal(normalizeInertiaOptions({ deceleration: 1, bounds: { left: 1, right: 0, top: 0, bottom: 1 } }), null);
    assert.ok(normalizeInertiaOptions(INERTIA_CONFIG));
});

// ---------------------------------------------------------------------------
// Required case 1: stationary release
// ---------------------------------------------------------------------------

test('stationary release: no move samples or stale last move starts no inertia', () => {
    const h1 = createHarness({ inertia: INERTIA_CONFIG });
    h1.setClock(0);
    h1.touch('touchstart', [[1, 10, 20]]);
    h1.setClock(50);
    h1.touch('touchend', [], [[1, 10, 20]]);

    assert.equal(h1.inertiaEvents().length, 0);
    assert.equal(h1.inertiaEnds().length, 0);
    assert.equal(h1.pendingFrame(), null);
    const end = h1.events.find((e) => e.type === 'dragEnd');
    assert.ok(end);
    assert.equal(end.distX, 0);
    assert.equal(end.distY, 0);
    h1.g.unset();

    // A real move happened, but the finger held still for >80ms before release.
    const h2 = createHarness({ inertia: INERTIA_CONFIG });
    h2.setClock(0);
    h2.touch('touchstart', [[1, 0, 0]]);
    h2.setClock(10);
    h2.touch('touchmove', [[1, 30, 10]]);
    h2.setClock(120);
    h2.touch('touchend', [], [[1, 30, 10]]);

    assert.equal(h2.inertiaEvents().length, 0);
    assert.equal(h2.inertiaEnds().length, 0);
    assert.equal(h2.pendingFrame(), null);
    const staleEnd = h2.events.find((e) => e.type === 'dragEnd');
    assert.equal(staleEnd.distX, 30);
    assert.equal(staleEnd.distY, 10);
    h2.g.unset();
});

// ---------------------------------------------------------------------------
// Required case 2: both axes hit bounds, one after the other
// ---------------------------------------------------------------------------

test('two axes hit their bounds in sequence and never leave the bounds', () => {
    const h = createHarness({ inertia: INERTIA_CONFIG });
    const timing = runStandardFlick(h);

    const start = h.events.find((e) => e.type === 'inertiaStart');
    assert.ok(start);
    assertPair([start.distX, start.distY], [70, 42]);
    assertPair([start.velocityX, start.velocityY], [1, 0.6]);
    assert.equal(start.deceleration, 0.01);

    // Pump one analytic frame at a time on a 10ms schedule.
    const expected = {
        10: { d: [79.5, 47.5], v: [0.9, 0.5], delta: [9.5, 5.5] },
        20: { d: [88, 52], v: [0.8, 0.4], delta: [8.5, 4.5] },
        30: { d: [95.5, 55.5], v: [0.7, 0.3], delta: [7.5, 3.5] },
        40: { d: [100, 58], v: [0, 0.2], delta: [4.5, 2.5] },
        50: { d: [100, 59.5], v: [0, 0.1], delta: [0, 1.5] },
    };
    const snapshots = [];

    for (const elapsed of [10, 20, 30, 40, 50]) {
        h.frameElapsed(timing.releaseTime, elapsed);
        const ev = h.inertiaEvents().at(-1);
        snapshots.push({ elapsed, ev });
        const exp = expected[elapsed];
        assertPair([ev.distX, ev.distY], exp.d, 1e-9, `dist at ${elapsed}ms`);
        assertPair([ev.velocityX, ev.velocityY], exp.v, 1e-9, `velocity at ${elapsed}ms`);
        assertPair([ev.deltaX, ev.deltaY], exp.delta, 1e-9, `delta at ${elapsed}ms`);
    }

    // At 40ms X has already hit right=100 (its hit time is ~36.75ms); Y is
    // still moving and reaches bottom=60 at ~60ms.
    const xHitIndex = h.inertiaEvents().findIndex((e) => near(e.distX, 100, 1e-9));
    assert.ok(xHitIndex >= 0, 'X axis reaches right bound');
    assert.equal(h.inertiaEvents()[xHitIndex].velocityX, 0);

    // Continue through the Y boundary and the settled end.
    h.frameElapsed(timing.releaseTime, 60);
    h.frameElapsed(timing.releaseTime, 70);
    const allInertia = h.inertiaEvents();
    const yHitIndex = allInertia.findIndex((e) => near(e.distY, 60, 1e-9));
    assert.ok(yHitIndex > xHitIndex, 'Y axis reaches bottom after X reaches right');
    assert.equal(allInertia[yHitIndex].velocityY, 0);

    for (const ev of allInertia) {
        assert.ok(ev.distX >= -100 - 1e-9 && ev.distX <= 100 + 1e-9, `distX ${ev.distX} in bounds`);
        assert.ok(ev.distY >= -60 - 1e-9 && ev.distY <= 60 + 1e-9, `distY ${ev.distY} in bounds`);
    }

    const ends = h.inertiaEnds();
    assert.equal(ends.length, 1);
    assert.equal(ends[0].reason, 'settled');
    assert.equal(ends[0].distX, 100);
    assert.equal(ends[0].distY, 60);
    assert.equal(ends[0].velocityX, 0);
    assert.equal(ends[0].velocityY, 0);
    assert.equal(h.g.isInertiaRunning(), false);
    assert.equal(h.pendingFrame(), null);

    // A late frame after settlement must not revive or duplicate the session.
    assert.equal(h.frame(timing.releaseTime + 500), false);
    assert.equal(h.inertiaEnds().length, 1);
    h.g.unset();
});

// ---------------------------------------------------------------------------
// Required case 3: long frame crosses a boundary and is clamped
// ---------------------------------------------------------------------------

test('long frame: analytic jump crossing a bound is clamped to the bound', () => {
    const h = createHarness({
        inertia: { bounds: { left: -200, right: 200, top: -200, bottom: 200 }, deceleration: 0.01 },
    });
    h.setClock(0);
    h.touch('touchstart', [[1, 0, 0]]);
    h.setClock(20);
    h.touch('touchmove', [[1, 0, 0]]);
    h.setClock(90);
    h.touch('touchmove', [[1, 140, 0]]);
    h.setClock(100);
    h.touch('touchend', [], [[1, 140, 0]]);

    assert.equal(h.inertiaEvents().length, 0);
    // One frame at 500ms elapsed would analytically overshoot far past 200.
    const ran = h.frame(600);
    assert.equal(ran, true);

    const inertia = h.inertiaEvents();
    assert.equal(inertia.length, 1);
    assert.equal(inertia[0].distX, 200);
    assert.equal(inertia[0].distY, 0);
    assert.equal(inertia[0].deltaX, 60);
    assert.equal(inertia[0].deltaY, 0);
    assert.equal(inertia[0].velocityX, 0);
    assert.equal(inertia[0].velocityY, 0);

    const ends = h.inertiaEnds();
    assert.equal(ends.length, 1);
    assert.equal(ends[0].reason, 'settled');
    assert.equal(ends[0].distX, 200);
    assert.equal(h.pendingFrame(), null);
    h.g.unset();
});

// ---------------------------------------------------------------------------
// Cadence independence: 16ms vs 40ms scheduling reach the same position at
// the common time point (80ms) and the same settled endpoint.
// ---------------------------------------------------------------------------

test('frame cadence does not matter: 16ms and 40ms schedules agree at shared times', () => {
    const config = {
        bounds: { left: -1000, right: 1000, top: -1000, bottom: 1000 },
        deceleration: 0.01,
    };

    // Single-axis flick (Y velocity 0) for an exact shared-time check.
    const singleAxisFlick = (h) => {
        h.setClock(0);
        h.touch('touchstart', [[1, 0, 0]]);
        h.setClock(20);
        h.touch('touchmove', [[1, 0, 0]]);
        h.setClock(90);
        h.touch('touchmove', [[1, 70, 0]]);
        h.setClock(100);
        h.touch('touchend', [], [[1, 70, 0]]);
    };

    const h16 = createHarness({ inertia: config });
    singleAxisFlick(h16);
    for (const e of [16, 32, 48, 64, 80]) {
        h16.frameElapsed(100, e);
    }
    const at80_16 = h16.inertiaEvents().at(-1);

    const h40 = createHarness({ inertia: config });
    singleAxisFlick(h40);
    for (const e of [40, 80]) {
        h40.frameElapsed(100, e);
    }
    const at80_40 = h40.inertiaEvents().at(-1);

    assert.ok(near(at80_16.distX, 118, 1e-9), `16ms cadence at 80ms: ${at80_16.distX}`);
    assert.ok(near(at80_40.distX, 118, 1e-9), `40ms cadence at 80ms: ${at80_40.distX}`);
    // Same analytic evaluation at the same monotonic time -> bit-identical.
    assert.equal(at80_16.distX, at80_40.distX);
    assert.equal(at80_16.distY, at80_40.distY);

    // Pump both to rest (velocity reaches zero at 100ms; rest x = 120).
    h16.frameElapsed(100, 96);
    h16.frameElapsed(100, 112);
    h40.frameElapsed(100, 120);

    assert.equal(h16.inertiaEnds().at(-1).reason, 'settled');
    assert.equal(h40.inertiaEnds().at(-1).reason, 'settled');
    assert.ok(near(h16.inertiaEnds().at(-1).distX, 120, 1e-9));
    assert.ok(near(h40.inertiaEnds().at(-1).distX, 120, 1e-9));
    assert.notEqual(h16.inertiaEvents().length, h40.inertiaEvents().length);
    h16.g.unset();
    h40.g.unset();
});

// ---------------------------------------------------------------------------
// Required case 4: a new touch preempts the glide and catches the position
// ---------------------------------------------------------------------------

test('new touch during glide interrupts at last visible position and continues dist', () => {
    const h = createHarness({
        inertia: { bounds: { left: -500, right: 500, top: -500, bottom: 500 }, deceleration: 0.001 },
    });
    const timing = runStandardFlick(h); // velocity (1, 0.6), p0 (70,42) with slow decel

    // Two frames: 16ms and 32ms elapsed.
    h.frameElapsed(timing.releaseTime, 16);
    const frame1 = h.inertiaEvents().at(-1);
    h.frameElapsed(timing.releaseTime, 32);
    const frame2 = h.inertiaEvents().at(-1);

    assert.ok(frame2.distX > frame1.distX);
    const caughtX = frame2.distX;
    const caughtY = frame2.distY;
    assert.equal(typeof h.pendingFrame(), 'function'); // a next frame is queued

    // The user presses again at clock 140 (client coords are arbitrary for the
    // continued dist frame; the coordinate base comes from the inertia state).
    h.setClock(140);
    h.touch('touchstart', [[1, 500, 500]]);

    const ends = h.inertiaEnds();
    assert.equal(ends.length, 1);
    assert.equal(ends[0].reason, 'interrupted');
    assertPair([ends[0].distX, ends[0].distY], [caughtX, caughtY], 1e-9, 'interrupted end at last visible');

    const starts = h.events.filter((e) => e.type === 'dragStart');
    assert.equal(starts.length, 2);
    const newStart = starts[1];
    assertPair([newStart.distX, newStart.distY], [caughtX, caughtY], 1e-9, 'new dragStart catches position');
    assert.equal(newStart.deltaX, 0);
    assert.equal(newStart.deltaY, 0);

    // Ordering guarantee: interrupted inertiaEnd is notified before new dragStart.
    const interruptedEndIndex = h.events.findIndex(
        (e) => e.type === 'inertiaEnd' && e.reason === 'interrupted',
    );
    const secondStartIndex = h.events.findIndex(
        (e, i) => e.type === 'dragStart'
            && h.events.slice(0, i).filter((x) => x.type === 'dragStart').length === 1,
    );
    assert.ok(interruptedEndIndex > -1 && secondStartIndex > interruptedEndIndex);

    // The old frame task was released; no stale frame can write into the new session.
    assert.equal(h.pendingFrame(), null);
    const inertiaCountAfterPreempt = h.inertiaEvents().length;
    assert.equal(h.frame(9999), false);
    assert.equal(h.inertiaEvents().length, inertiaCountAfterPreempt);

    // Real movement of the new touch accumulates on top of the caught position.
    h.setClock(150);
    h.touch('touchmove', [[1, 520, 10]]);
    const newDrag = h.events.filter((e) => e.type === 'drag').at(-1);
    assert.equal(newDrag.deltaX, 20);
    assert.equal(newDrag.deltaY, -490);
    assertPair([newDrag.distX, newDrag.distY], [caughtX + 20, caughtY - 490], 1e-9, 'new drag dist continues');

    // End the new drag with only one move sample -> no new inertia session.
    h.setClock(151);
    h.touch('touchend', [], [[1, 520, 10]]);
    assert.equal(h.events.filter((e) => e.type === 'inertiaStart').length, 1);
    assert.equal(h.g.isFlag(), false);
    h.g.unset();
});

// ---------------------------------------------------------------------------
// Required case 5: callback reentrancy (stop / unset / trigger next drag)
// ---------------------------------------------------------------------------

test('callback reentrancy: stop, unset and next-drag from inertia callbacks stay consistent', async (t) => {
    const config = {
        bounds: { left: -500, right: 500, top: -500, bottom: 500 },
        deceleration: 0.01,
    };

    await t.test('stop() inside inertia emits exactly one stopped end and stops frames', () => {
        const h = createHarness({ inertia: config });
        h.g.on('inertia', () => {
            if (!h.__stopped) {
                h.__stopped = true;
                h.g.stop();
            }
        });
        runStandardFlick(h);
        h.frameElapsed(100, 16);

        assert.equal(h.inertiaEvents().length, 1);
        const ends = h.inertiaEnds();
        assert.equal(ends.length, 1);
        assert.equal(ends[0].reason, 'stopped');
        assertPair([ends[0].distX, ends[0].distY], [h.inertiaEvents()[0].distX, h.inertiaEvents()[0].distY], 0, 'stop closes at last emitted');
        // The end event follows the inertia event.
        const lastInertiaIndex = h.events.map((e) => e.type).lastIndexOf('inertia');
        const endIndex = h.events.map((e) => e.type).lastIndexOf('inertiaEnd');
        assert.ok(endIndex > lastInertiaIndex);
        assert.equal(h.g.isInertiaRunning(), false);
        assert.equal(h.pendingFrame(), null);
        // Any later frame tick is a no-op and cannot duplicate the end.
        assert.equal(h.frame(1000), false);
        assert.equal(h.inertiaEnds().length, 1);
        h.g.unset();
    });

    await t.test('unset() inside inertiaStart releases frames and emits no inertiaEnd', () => {
        const h = createHarness({ inertia: config });
        h.g.on('inertiaStart', () => h.g.unset());
        runStandardFlick(h);

        assert.equal(h.events.filter((e) => e.type === 'inertiaStart').length, 1);
        assert.equal(h.inertiaEvents().length, 0);
        assert.equal(h.inertiaEnds().length, 0);
        assert.equal(h.pendingFrame(), null);
        assert.equal((h.element.listeners.get('touchstart') || []).length, 0);
        assert.equal(h.frame(500), false);
    });

    await t.test('triggering the next drag inside inertia interrupts once and continues', () => {
        const h = createHarness({ inertia: config });
        let triggered = false;
        h.g.on('inertia', () => {
            if (!triggered) {
                triggered = true;
                h.touch('touchstart', [[1, 400, 400]]);
            }
        });
        runStandardFlick(h);
        h.frameElapsed(100, 16); // first frame at (84.72, 50.32)

        const ends = h.inertiaEnds();
        assert.equal(ends.length, 1);
        assert.equal(ends[0].reason, 'interrupted');
        assert.ok(near(ends[0].distX, 84.72, 1e-9));
        assert.ok(near(ends[0].distY, 50.32, 1e-9));

        const starts = h.events.filter((e) => e.type === 'dragStart');
        assert.equal(starts.length, 2);
        assertPair([starts[1].distX, starts[1].distY], [84.72, 50.32], 1e-9);
        assert.equal(h.pendingFrame(), null);

        h.setClock(150);
        h.touch('touchmove', [[1, 420, 420]]);
        const drag = h.events.filter((e) => e.type === 'drag').at(-1);
        assertPair([drag.distX, drag.distY], [104.72, 70.32], 1e-9);

        h.touch('touchend', [], [[1, 420, 420]]);
        h.g.unset();
    });

    await t.test('unset() inside the settled inertiaEnd is safe and does not double-end', () => {
        const h = createHarness({
            inertia: { bounds: { left: -200, right: 200, top: -200, bottom: 200 }, deceleration: 0.01 },
        });
        h.g.on('inertiaEnd', (e) => {
            if (e.reason === 'settled') {
                h.g.unset();
            }
        });
        h.setClock(0);
        h.touch('touchstart', [[1, 0, 0]]);
        h.setClock(20);
        h.touch('touchmove', [[1, 0, 0]]);
        h.setClock(90);
        h.touch('touchmove', [[1, 140, 0]]);
        h.setClock(100);
        h.touch('touchend', [], [[1, 140, 0]]);
        h.frame(600);

        assert.equal(h.inertiaEnds().length, 1);
        assert.equal(h.inertiaEnds()[0].reason, 'settled');
        assert.equal((h.element.listeners.get('touchstart') || []).length, 0);
    });
});

// ---------------------------------------------------------------------------
// Eligibility exclusions and default-off behavior
// ---------------------------------------------------------------------------

test('inertia stays off without the option and rejects cancel/mouse/pinch/out-of-bounds', () => {
    // Default disabled: the same flick produces no inertia lifecycle.
    const hOff = createHarness();
    runStandardFlick(hOff);
    assert.equal(hOff.events.filter((e) => e.type.startsWith('inertia')).length, 0);
    assert.equal(hOff.pendingFrame(), null);
    hOff.g.unset();

    // touchcancel is not a normal touchend.
    const hCancel = createHarness({ inertia: INERTIA_CONFIG });
    runStandardFlick(hCancel, 'touchcancel');
    assert.equal(hCancel.inertiaEvents().length, 0);
    assert.equal(hCancel.inertiaEnds().length, 0);
    hCancel.g.unset();

    // Mouse operations never start inertia, even with the option configured.
    const hMouse = createHarness({ inertia: INERTIA_CONFIG, events: ['mouse'] });
    mouseDispatch(hMouse, 'mousedown', 10, 20, hMouse.element);
    mouseDispatch(hMouse, 'mousemove', 30, 25);
    mouseDispatch(hMouse, 'mousemove', 45, 30);
    mouseDispatch(hMouse, 'mouseup', 45, 30);
    const mouseEnd = hMouse.events.find((e) => e.type === 'dragEnd');
    assert.ok(mouseEnd);
    assert.equal(mouseEnd.distX, 35);
    assert.equal(mouseEnd.distY, 10);
    assert.equal(hMouse.inertiaEvents().length, 0);
    assert.equal(hMouse.inertiaEnds().length, 0);
    hMouse.g.unset();

    // A gesture that experienced pinch (two fingers) is ineligible.
    const hPinch = createHarness({ inertia: INERTIA_CONFIG });
    hPinch.setClock(0);
    hPinch.touch('touchstart', [[1, 0, 0], [2, 100, 0]]);
    hPinch.setClock(20);
    hPinch.touch('touchmove', [[1, 0, 0], [2, 120, 0]]);
    hPinch.setClock(40);
    hPinch.touch('touchmove', [[1, 0, 0], [2, 140, 0]]);
    hPinch.setClock(50);
    hPinch.touch('touchend', [], [[1, 0, 0], [2, 140, 0]]);
    assert.ok(hPinch.events.some((e) => e.type === 'pinchStart'));
    assert.ok(hPinch.events.some((e) => e.type === 'pinchEnd'));
    assert.equal(hPinch.inertiaEvents().length, 0);
    assert.equal(hPinch.inertiaEnds().length, 0);
    hPinch.g.unset();

    // Release already outside the bounds -> no inertia (real drag is unclamped).
    const hOutOfBounds = createHarness({
        inertia: { bounds: { left: -50, right: 50, top: -50, bottom: 50 }, deceleration: 0.01 },
    });
    runStandardFlick(hOutOfBounds); // release at (70, 42): x is beyond right=50
    assert.equal(hOutOfBounds.events.filter((e) => e.type === 'inertiaStart').length, 0);
    assert.equal(hOutOfBounds.inertiaEvents().length, 0);
    const oobEnd = hOutOfBounds.events.find((e) => e.type === 'dragEnd');
    assert.equal(oobEnd.distX, 70); // the real drag was never clamped
    assert.equal(oobEnd.distY, 42);
    hOutOfBounds.g.unset();
});

// ---------------------------------------------------------------------------
// Preempted touch then becomes pinch: existing pinch/keepDragging behavior
// is untouched and the dead inertia session never writes again.
// ---------------------------------------------------------------------------

test('new touch that turns into pinch keeps Gesto pinch behavior and inertia stays dead', () => {
    const h = createHarness({
        inertia: { bounds: { left: -1000, right: 1000, top: -1000, bottom: 1000 }, deceleration: 0.001 },
        keepDragging: true,
        pinchThreshold: Infinity,
    });
    const timing = runStandardFlick(h);
    h.frameElapsed(timing.releaseTime, 16);
    const caught = h.inertiaEvents().at(-1);

    // New single touch preempts the glide.
    h.setClock(200);
    h.touch('touchstart', [[1, 300, 300]]);
    assert.equal(h.inertiaEnds().at(-1).reason, 'interrupted');
    const caughtX = caught.distX;
    const caughtY = caught.distY;

    // Second finger joins -> pinch starts under the existing Gesto rules.
    h.setClock(210);
    h.touch('touchstart', [[1, 300, 300], [2, 400, 300]]);
    assert.ok(h.events.some((e) => e.type === 'pinchStart'));

    h.setClock(220);
    h.touch('touchmove', [[1, 300, 300], [2, 440, 300]]);
    const pinch = h.events.filter((e) => e.type === 'pinch').at(-1);
    assert.ok(pinch, 'pinch event emitted');
    assert.ok(pinch.scale > 1, `pinch scale grew: ${pinch.scale}`);

    // The old inertia frame task is gone and no inertia event leaks afterwards.
    const inertiaCount = h.inertiaEvents().length;
    assert.equal(h.pendingFrame(), null);
    assert.equal(h.frame(5000), false);
    assert.equal(h.inertiaEvents().length, inertiaCount);

    // End the pinch with one finger remaining -> keepDragging keeps the drag.
    h.setClock(230);
    h.touch('touchend', [[1, 300, 300]], [[2, 440, 300]]);
    assert.equal(h.g.isFlag(), true, 'keepDragging keeps the gesture alive');

    h.setClock(240);
    h.touch('touchmove', [[1, 320, 310]]);
    const keptDrag = h.events.filter((e) => e.type === 'drag').at(-1);
    assert.ok(keptDrag, 'drag continues after pinch end');
    // The remaining finger's own delta is delivered as the event delta...
    assert.equal(keptDrag.deltaX, 20);
    assert.equal(keptDrag.deltaY, 10);
    // ...while the cumulative dist still contains the caught inertia base
    // (plus Gesto's existing pinch-store aggregation).
    assert.ok(keptDrag.distX > caughtX, `post-pinch distX ${keptDrag.distX} continues from caught ${caughtX}`);
    assert.ok(keptDrag.distY > caughtY, `post-pinch distY ${keptDrag.distY} continues from caught ${caughtY}`);

    h.setClock(250);
    h.touch('touchend', [], [[1, 320, 310]]);
    assert.equal(h.g.isFlag(), false);
    h.g.unset();
});

// ---------------------------------------------------------------------------
// Coordinate continuity across a settled inertia followed by another touch
// ---------------------------------------------------------------------------

test('after settled inertia the next drag starts from the resting position', () => {
    const h = createHarness({
        inertia: { bounds: { left: -1000, right: 1000, top: -1000, bottom: 1000 }, deceleration: 0.01 },
    });
    h.setClock(0);
    h.touch('touchstart', [[1, 0, 0]]);
    h.setClock(20);
    h.touch('touchmove', [[1, 0, 0]]);
    h.setClock(90);
    h.touch('touchmove', [[1, 70, 0]]);
    h.setClock(100);
    h.touch('touchend', [], [[1, 70, 0]]);
    // Run to rest: final x = 120.
    for (const e of [16, 32, 48, 64, 80, 96, 112]) {
        h.frameElapsed(100, e);
    }
    const settled = h.inertiaEnds().at(-1);
    assert.equal(settled.reason, 'settled');
    assert.ok(near(settled.distX, 120, 1e-9));

    // A later touch catches the resting coordinate.
    h.setClock(500);
    h.touch('touchstart', [[1, 10, 10]]);
    const secondStart = h.events.filter((e) => e.type === 'dragStart').at(-1);
    assert.ok(near(secondStart.distX, 120, 1e-9));
    assert.equal(secondStart.deltaX, 0);
    h.setClock(510);
    h.touch('touchmove', [[1, 40, 10]]);
    const secondDrag = h.events.filter((e) => e.type === 'drag').at(-1);
    assert.equal(secondDrag.deltaX, 30);
    assert.ok(near(secondDrag.distX, 150, 1e-9));
    h.touch('touchend', [], [[1, 40, 10]]);
    h.g.unset();
});
