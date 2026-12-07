const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const domino = require('../vendor/domino');
const { createRealm, area, pointer, touch } = require('../tools/runtime.cjs');

// Collect every gesture type emitted by a manager into one ordered log.
function watch(manager, names, sink) {
    manager.on(names.join(' '), function (e) { sink.push(e.type); });
}

test('suspend/resume are chainable and idempotent; suspend inside panstart aborts the rest of that chain', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        recognizers: [
            [H.Pan, { threshold: 1 }],
            [H.Tap],
            [H.Press, { time: 100 }]
        ]
    });

    const log = [];
    watch(manager, ['panstart', 'panmove', 'pan', 'panleft', 'panright', 'panup', 'pandown',
        'panend', 'pancancel', 'tap', 'doubletap', 'press', 'pressup'], log);

    let rawInputs = 0;
    manager.on('hammer.input', function () { rawInputs++; });

    // Suspend from within the panstart emission (one-shot hook). The already
    // delivered panstart stays on the log; nothing else from this input may
    // be notified.
    const suspendInPanStart = function () {
        manager.off('panstart', suspendInPanStart);
        manager.suspend();
    };
    manager.on('panstart', suspendInPanStart);

    pointer(r, el, 'pointerdown', 1, 0);
    r.clock.tick(30);
    pointer(r, el, 'pointermove', 1, 20); // crosses threshold -> panstart -> suspend

    assert.deepEqual(log, ['panstart', 'pancancel']);
    assert.equal(log.filter(function (t) { return t === 'pancancel'; }).length, 1);

    // Repeated suspend is a no-op: no second cancel, and the call is chainable.
    assert.equal(manager.suspend(), manager);
    assert.equal(manager.suspend(), manager);
    assert.deepEqual(log, ['panstart', 'pancancel']);

    // Raw input observation keeps flowing while suspended; the old finger's
    // move and lift are tracked but produce no recognition events.
    const rawAtSuspend = rawInputs;
    pointer(r, el, 'pointermove', 1, 40);
    pointer(r, el, 'pointerup', 1, 40);
    assert.equal(rawInputs - rawAtSuspend, 2);
    assert.deepEqual(log, ['panstart', 'pancancel']);
    assert.equal(manager.input.store.length, 0);

    // The old group drained on the lift above, so resume releases isolation.
    assert.equal(manager.resume(), manager);
    assert.equal(manager.resume(), manager); // idempotent
    assert.equal(manager._quarantine, null);

    // A brand-new contact (new pointerId) is recognized from its own input.
    let freshPanStart = null;
    manager.on('panstart', function (e) { freshPanStart = e; });
    pointer(r, el, 'pointerdown', 2, 0);
    r.clock.tick(30);
    pointer(r, el, 'pointermove', 2, 30);
    pointer(r, el, 'pointerup', 2, 30);

    assert.ok(log.indexOf('panend') > -1, 'fresh pan must reach panend');
    assert.equal(freshPanStart.pointers[0].pointerId, 2);
    assert.equal(manager.input.store.length, 0);
    manager.destroy();
});

test('TouchInput two-finger pinch: one cancel only; release one finger then resume keeps the group isolated; fresh pinch uses new identifiers', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.TouchInput,
        recognizers: [[H.Pinch, { enable: true, threshold: 0.01 }]]
    });

    const log = [];
    watch(manager, ['pinchstart', 'pinchmove', 'pinch', 'pinchin', 'pinchout', 'pinchend', 'pinchcancel'], log);

    // Suspend inside the pinchstart chain (re-entrant case for TouchInput).
    const suspendInPinchStart = function () {
        manager.off('pinchstart', suspendInPinchStart);
        manager.suspend();
    };
    manager.on('pinchstart', suspendInPinchStart);

    touch(r, el, 'touchstart', [[1, 0], [2, 10]], [[1, 0], [2, 10]]);
    r.clock.tick(30);
    touch(r, el, 'touchmove', [[2, 20], [1, 0]], [[2, 20]]); // scale ~2 -> pinchstart

    assert.deepEqual(log, ['pinchstart', 'pinchcancel']);
    assert.equal(log.filter(function (t) { return t === 'pinchcancel'; }).length, 1);
    assert.deepEqual(Object.keys(manager._quarantine.ids).sort(), ['1', '2']);

    // Release only finger 2 while still suspended.
    touch(r, el, 'touchend', [[1, 0]], [[2, 20]]);
    assert.deepEqual(Object.keys(manager._quarantine.ids), ['1']);
    assert.deepEqual(Object.keys(manager.input.targetIds).sort(), ['1']);
    assert.deepEqual(log, ['pinchstart', 'pinchcancel']);

    // Close the "popup" while the old finger 1 is still down: isolation continues.
    assert.equal(manager.resume(), manager);
    assert.ok(manager._quarantine, 'remaining old finger keeps the group isolated after resume');
    assert.deepEqual(Object.keys(manager._quarantine.ids), ['1']);

    // Moving the remaining finger after resume must not restart pinch.
    touch(r, el, 'touchmove', [[1, 50]], [[1, 50]]);
    assert.deepEqual(log, ['pinchstart', 'pinchcancel']);

    // Release the last old finger -> the whole group drains.
    touch(r, el, 'touchend', [], [[1, 50]]);
    assert.equal(manager._quarantine, null);
    assert.deepEqual(Object.keys(manager.input.targetIds), []);
    assert.deepEqual(log, ['pinchstart', 'pinchcancel']);

    // A completely new two-finger group (identifiers 3/4) computes its own
    // scale from its own initial input, untouched by ids 1/2 or old scale.
    let freshPinchStart = null;
    manager.on('pinchstart', function (e) { freshPinchStart = e; });
    touch(r, el, 'touchstart', [[3, 0], [4, 10]], [[3, 0], [4, 10]]);
    r.clock.tick(30);
    touch(r, el, 'touchmove', [[4, 30], [3, 0]], [[4, 30]]);
    assert.ok(freshPinchStart, 'fresh pinchstart after drain');
    assert.ok(freshPinchStart.scale > 2.5, 'fresh scale computed from the new pair, got ' + freshPinchStart.scale);
    // pointers is a VM-realm array; compare primitive ids via join.
    assert.equal(freshPinchStart.pointers.map(function (p) { return p.identifier; }).sort().join(','), '3,4');

    touch(r, el, 'touchend', [], [[4, 30], [3, 0]]);
    assert.ok(log.indexOf('pinchend') > -1, 'fresh pinch must end');
    assert.deepEqual(Object.keys(manager.input.targetIds), []);
    manager.destroy();
});

test('PointerEventInput: contacts added during isolation and pointercancel are tracked until the group drains', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Pan, { threshold: 1 }]]
    });

    const log = [];
    watch(manager, ['panstart', 'pan', 'panend', 'pancancel'], log);
    let rawInputs = 0;
    manager.on('hammer.input', function () { rawInputs++; });

    // An ordinary active pan, then suspend from outside the dispatch chain.
    pointer(r, el, 'pointerdown', 1, 0);
    r.clock.tick(30);
    pointer(r, el, 'pointermove', 1, 20);
    assert.deepEqual(log, ['panstart', 'pan']);
    const rawAtSuspend = rawInputs;

    manager.suspend();
    assert.deepEqual(log, ['panstart', 'pan', 'pancancel']);
    assert.equal(manager.suspend(), manager); // idempotent

    // A brand-new contact joins while suspended and is added to the group.
    pointer(r, el, 'pointerdown', 2, 100);
    assert.deepEqual(Object.keys(manager._quarantine.ids).sort(), ['1', '2']);

    pointer(r, el, 'pointermove', 1, 25);
    pointer(r, el, 'pointermove', 2, 110);
    assert.deepEqual(log, ['panstart', 'pan', 'pancancel'], 'moves while isolated stay silent');

    // Cancel the old finger; the suspended-period contact remains.
    pointer(r, el, 'pointercancel', 1, 25);
    assert.deepEqual(Object.keys(manager._quarantine.ids), ['2']);

    // Resume while the added finger is still down -> still isolated.
    manager.resume();
    assert.ok(manager._quarantine);
    pointer(r, el, 'pointermove', 2, 120);
    assert.deepEqual(log, ['panstart', 'pan', 'pancancel']);

    // Cancel the last group contact -> release. Every isolated event still
    // reached the raw hammer.input channel (6 events after suspend).
    pointer(r, el, 'pointercancel', 2, 120);
    assert.equal(manager._quarantine, null);
    assert.equal(manager.input.store.length, 0);
    assert.equal(rawInputs - rawAtSuspend, 6);

    // Next brand-new contact (pointerId 7) recognizes normally.
    let freshPanStart = null;
    manager.on('panstart', function (e) { freshPanStart = e; });
    pointer(r, el, 'pointerdown', 7, 0);
    r.clock.tick(30);
    pointer(r, el, 'pointermove', 7, 40);
    pointer(r, el, 'pointerup', 7, 40);
    assert.ok(log.indexOf('panend') > -1);
    assert.equal(freshPanStart.pointers[0].pointerId, 7);
    assert.equal(manager.input.store.length, 0);
    manager.destroy();
});

test('suspend voids pending press timers; an already-fired press never gets pressup for the old finger', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);

    // Part A: a press timer still waiting when suspend is called is cancelled.
    const m1 = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Press, { time: 100 }]]
    });
    const eventsA = [];
    m1.on('press pressup', function (e) { eventsA.push(e.type); });

    pointer(r, el, 'pointerdown', 1, 10);
    r.clock.tick(50);
    assert.equal(r.clock.pending(), 1, 'press timer is pending');
    m1.suspend();
    assert.equal(r.clock.pending(), 0, 'suspend clears the pending press timer');
    r.clock.tick(1000);
    assert.deepEqual(eventsA, []);

    pointer(r, el, 'pointerup', 1, 10); // lift during isolation: no press/pressup
    assert.deepEqual(eventsA, []);
    m1.resume();
    m1.destroy();

    // Part B: press already fired before suspend. Resume while the old finger
    // is still down, then lift after resume but before the group drains:
    // no pressup may be synthesized. A later fresh press works with pressup.
    const m2 = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Press, { time: 50 }]]
    });
    const eventsB = [];
    m2.on('press pressup', function (e) { eventsB.push(e.type); });

    pointer(r, el, 'pointerdown', 2, 20);
    r.clock.tick(60); // press timer (50ms) fires
    assert.deepEqual(eventsB, ['press']);

    m2.suspend(); // old finger 2 still down -> quarantine {2}
    m2.resume();  // closing the popup with the finger still down
    assert.ok(m2._quarantine, 'old finger keeps isolation after resume');

    pointer(r, el, 'pointerup', 2, 20); // lift inside the draining group
    assert.deepEqual(eventsB, ['press'], 'fired press must not be followed by pressup');
    assert.equal(m2._quarantine, null);

    pointer(r, el, 'pointerdown', 3, 30);
    r.clock.tick(60);
    assert.deepEqual(eventsB, ['press', 'press']);
    pointer(r, el, 'pointerup', 3, 30);
    assert.deepEqual(eventsB, ['press', 'press', 'pressup']);

    m2.destroy();
    r.clock.tick(1000);
    assert.equal(r.clock.pending(), 0, 'destroy leaves no timers');
});

test('suspend discards tap/doubletap timers and multi-tap history; a fresh double-tap is recognized afterwards', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        // The upstream preset links doubletap with tap via recognizeWith so
        // both recognizers process the same end cycle.
        recognizers: [
            [H.Tap, { event: 'tap', interval: 300, time: 250, threshold: 9 }],
            [H.Tap, { event: 'doubletap', taps: 2, interval: 300, time: 250, threshold: 9 }, ['tap']]
        ]
    });

    const log = [];
    manager.on('tap doubletap', function (e) { log.push(e.type); });
    const doubleTap = manager.get('doubletap');

    // First tap of a prospective double tap: 'tap' fires immediately, the
    // doubletap recognizer keeps count/history for its interval window.
    pointer(r, el, 'pointerdown', 1, 10);
    r.clock.tick(40);
    pointer(r, el, 'pointerup', 1, 10);
    assert.deepEqual(log, ['tap']);
    assert.equal(doubleTap.count, 1);
    assert.notEqual(doubleTap.pTime, false);

    manager.suspend();
    assert.equal(doubleTap.count, 0, 'multi-tap count voided');
    assert.equal(doubleTap.pTime, false, 'multi-tap time voided');
    assert.equal(doubleTap.pCenter, false, 'multi-tap center voided');
    assert.equal(r.clock.pending(), 0, 'no tap/doubletap timers pending');

    r.clock.tick(2000); // any surviving timer would emit here
    assert.deepEqual(log, ['tap']);

    manager.resume(); // no active contacts at suspend -> group already empty
    assert.equal(manager._quarantine, null);

    // A brand-new double tap built from its own timing/positions works.
    function tap(id, x) {
        pointer(r, el, 'pointerdown', id, x);
        r.clock.tick(40);
        pointer(r, el, 'pointerup', id, x);
    }
    tap(2, 20);
    r.clock.tick(100); // inside the 300ms multi-tap interval of the NEW history
    tap(3, 22);

    assert.equal(log.filter(function (t) { return t === 'doubletap'; }).length, 1);
    assert.equal(log.filter(function (t) { return t === 'tap'; }).length, 3);
    manager.destroy();
});

test('TouchInput touchcancel during isolation drains the group and a fresh touch pan works', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.TouchInput,
        recognizers: [[H.Pan, { threshold: 1 }]]
    });

    const log = [];
    watch(manager, ['panstart', 'pan', 'panend', 'pancancel'], log);

    touch(r, el, 'touchstart', [[1, 0]], [[1, 0]]);
    r.clock.tick(30);
    touch(r, el, 'touchmove', [[1, 30]], [[1, 30]]);
    assert.deepEqual(log, ['panstart', 'pan']);

    manager.suspend();
    assert.deepEqual(log, ['panstart', 'pan', 'pancancel']);

    // Native touchcancel for the tracked touch while suspended.
    touch(r, el, 'touchcancel', [], [[1, 30]]);
    assert.deepEqual(Object.keys(manager.input.targetIds), []);
    assert.deepEqual(log, ['panstart', 'pan', 'pancancel']);

    manager.resume();
    assert.equal(manager._quarantine, null);

    let freshPanStart = null;
    manager.on('panstart', function (e) { freshPanStart = e; });
    touch(r, el, 'touchstart', [[9, 0]], [[9, 0]]);
    r.clock.tick(30);
    touch(r, el, 'touchmove', [[9, 40]], [[9, 40]]);
    touch(r, el, 'touchend', [], [[9, 40]]);

    assert.ok(log.indexOf('panend') > -1);
    assert.equal(freshPanStart.pointers[0].identifier, 9);
    assert.deepEqual(Object.keys(manager.input.targetIds), []);
    manager.destroy();
});

test('TouchInput: a touch added during suspension joins the group and blocks until every touch lifts', () => {
    const r = createRealm(), H = r.Hammer, el = area(r);
    const manager = new H.Manager(el, {
        inputClass: H.TouchInput,
        recognizers: [[H.Pan, { threshold: 1 }]]
    });

    const log = [];
    watch(manager, ['panstart', 'pancancel', 'panend'], log);

    touch(r, el, 'touchstart', [[1, 0]], [[1, 0]]);
    r.clock.tick(20);
    touch(r, el, 'touchmove', [[1, 20]], [[1, 20]]);
    assert.deepEqual(log, ['panstart']);

    manager.suspend();
    assert.deepEqual(log, ['panstart', 'pancancel']);

    // Second touch arrives while suspended; all current touches are in the group.
    touch(r, el, 'touchstart', [[1, 20], [2, 60]], [[2, 60]]);
    assert.deepEqual(Object.keys(manager._quarantine.ids).sort(), ['1', '2']);

    touch(r, el, 'touchmove', [[1, 25], [2, 70]], [[1, 25], [2, 70]]);
    assert.deepEqual(log, ['panstart', 'pancancel']);

    // Resume with both fingers still down: isolation continues.
    manager.resume();
    assert.ok(manager._quarantine);

    touch(r, el, 'touchend', [[2, 70]], [[1, 25]]); // release id 1
    assert.deepEqual(Object.keys(manager._quarantine.ids), ['2']);

    touch(r, el, 'touchend', [], [[2, 70]]); // release id 2: group drains
    assert.equal(manager._quarantine, null);
    assert.deepEqual(Object.keys(manager.input.targetIds), []);
    assert.deepEqual(log, ['panstart', 'pancancel']);

    // Next single-touch group (identifier 5) pans normally.
    let freshPanStart = null;
    manager.on('panstart', function (e) { freshPanStart = e; });
    touch(r, el, 'touchstart', [[5, 0]], [[5, 0]]);
    r.clock.tick(20);
    touch(r, el, 'touchmove', [[5, 35]], [[5, 35]]);
    touch(r, el, 'touchend', [], [[5, 35]]);
    assert.ok(log.indexOf('panend') > -1);
    assert.equal(freshPanStart.pointers[0].identifier, 5);
    manager.destroy();
});

test('multiple managers stay independent; suspend then destroy clears timers and DOM listeners', () => {
    const r = createRealm(), H = r.Hammer;
    const el1 = area(r), el2 = area(r);

    const m1 = new H.Manager(el1, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Pan, { threshold: 1 }], [H.Press, { time: 80 }]]
    });
    const m2 = new H.Manager(el2, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Pan, { threshold: 1 }]]
    });

    const log1 = [], log2 = [];
    m1.on('panstart pancancel press', function (e) { log1.push(e.type); });
    m2.on('panstart pancancel panend', function (e) { log2.push(e.type); });

    // m1 has an active pan and a pending press timer.
    pointer(r, el1, 'pointerdown', 1, 0);
    r.clock.tick(20);
    pointer(r, el1, 'pointermove', 1, 20);
    assert.deepEqual(log1, ['panstart']);

    m1.suspend();
    assert.deepEqual(log1, ['panstart', 'pancancel']);
    assert.equal(r.clock.pending(), 0, 'm1 suspend clears its press timer');

    // m2 is a separate manager on another target and keeps recognizing.
    pointer(r, el2, 'pointerdown', 2, 0);
    r.clock.tick(20);
    pointer(r, el2, 'pointermove', 2, 25);
    assert.deepEqual(log2, ['panstart']);

    // Destroy m1 right after suspend: timers and listeners must be gone.
    m1.destroy();
    r.clock.tick(1000);
    assert.equal(r.clock.pending(), 0);

    // Events for m1's old pointer reach the shared window but its listeners
    // were removed; they must not throw or add events to m1's log.
    pointer(r, el1, 'pointermove', 1, 99);
    pointer(r, el1, 'pointerup', 1, 99);
    assert.deepEqual(log1, ['panstart', 'pancancel']);

    // m2 finishes its own gesture normally.
    pointer(r, el2, 'pointerup', 2, 25);
    assert.ok(log2.indexOf('panend') > -1);
    m2.destroy();
});

test('shipped browser demo bundle exposes the suspend/resume API and works under Domino', () => {
    const bundlePath = path.join(__dirname, '..', 'demo', 'hammer.bundle.js');
    assert.ok(fs.existsSync(bundlePath), 'run tools/build-demo.cjs to generate demo/hammer.bundle.js');
    const bundle = fs.readFileSync(bundlePath, 'utf8');

    const window = domino.createWindow('<!doctype html><html><body><div id="pad"></div></body></html>');
    const sandboxModule = { exports: {} };
    const context = {
        window: window,
        document: window.document,
        navigator: window.navigator,
        console: console,
        Date: Date,
        setTimeout: setTimeout,
        clearTimeout: clearTimeout,
        module: sandboxModule
    };
    window.setTimeout = setTimeout;
    window.clearTimeout = clearTimeout;
    vm.runInNewContext(bundle, context, { filename: 'demo/hammer.bundle.js' });

    const H = sandboxModule.exports.Hammer || window.Hammer;
    assert.equal(typeof H.Manager.prototype.suspend, 'function');
    assert.equal(typeof H.Manager.prototype.resume, 'function');

    const el = window.document.getElementById('pad');
    const manager = new H.Manager(el, {
        inputClass: H.PointerEventInput,
        recognizers: [[H.Pan, { threshold: 1 }]]
    });
    assert.equal(manager.suspend(), manager);
    assert.equal(manager.resume(), manager);
    manager.destroy();
});

test('demo page wiring: open suspends the shared manager, close resumes, mask switch and mask click work', () => {
    const demoDir = path.join(__dirname, '..', 'demo');
    const html = fs.readFileSync(path.join(demoDir, 'index.html'), 'utf8');
    const bundle = fs.readFileSync(path.join(demoDir, 'hammer.bundle.js'), 'utf8');
    const appJs = fs.readFileSync(path.join(demoDir, 'app.js'), 'utf8');

    const window = domino.createWindow(html);
    const sandboxModule = { exports: {} };
    const sandbox = {
        window: window,
        document: window.document,
        navigator: window.navigator,
        console: console,
        Date: Date,
        setTimeout: setTimeout,
        clearTimeout: clearTimeout,
        // The demo's status refresh interval is irrelevant to this replay.
        setInterval: function () { return 0; },
        clearInterval: function () { },
        module: sandboxModule
    };
    const context = vm.createContext(sandbox);
    vm.runInContext(bundle, context, { filename: 'demo/hammer.bundle.js' });
    vm.runInContext(appJs, context, { filename: 'demo/app.js' });

    const doc = window.document;
    const statusText = doc.getElementById('statusText');
    const pill = doc.getElementById('statusPill');
    const overlay = doc.getElementById('overlay');
    const mask = doc.getElementById('mask');
    const openBtn = doc.getElementById('openBtn');
    const closeBtn = doc.getElementById('closeBtn');
    const maskToggle = doc.getElementById('maskToggle');
    const maskToggleTop = doc.getElementById('maskToggleTop');
    const modalBtnA = doc.getElementById('modalBtnA');
    const countA = doc.getElementById('countA');

    function dispatch(el, type) {
        const e = doc.createEvent('Event');
        e.initEvent(type, true, true);
        el.dispatchEvent(e);
    }

    assert.equal(statusText.textContent, '运行中');

    // Opening the modal drives the same long-lived manager into suspend.
    dispatch(openBtn, 'click');
    assert.ok(overlay.classList.contains('open'));
    assert.equal(statusText.textContent, '已暂停 · 输入交给弹窗');
    assert.ok(pill.classList.contains('suspended'));

    // Modal controls still receive their own input while the manager is paused.
    dispatch(modalBtnA, 'click');
    dispatch(modalBtnA, 'click');
    assert.equal(countA.textContent, '2');

    // The mask switch (inside the modal) toggles the backdrop and syncs the
    // toolbar switch.
    maskToggle.checked = false;
    dispatch(maskToggle, 'change');
    assert.ok(mask.classList.contains('off'));
    assert.equal(maskToggleTop.checked, false);

    maskToggle.checked = true;
    dispatch(maskToggle, 'change');
    assert.ok(!mask.classList.contains('off'));
    assert.equal(maskToggleTop.checked, true);

    // Clicking the mask closes the modal and resumes the manager.
    dispatch(mask, 'click');
    assert.ok(!overlay.classList.contains('open'));
    assert.equal(statusText.textContent, '运行中');
    assert.ok(!pill.classList.contains('suspended'));

    // The explicit close button path also resumes.
    dispatch(openBtn, 'click');
    assert.ok(pill.classList.contains('suspended'));
    dispatch(closeBtn, 'click');
    assert.equal(statusText.textContent, '运行中');
});
