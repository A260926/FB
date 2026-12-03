'use strict';

/**
 * focused tests for the descriptor based Mousetrap bindings
 *
 * run with:  node --test task_support/feature.test.cjs
 *
 * the tests never wait for real time: a manual clock is injected into the
 * descriptor engine and prefix timers are flushed with clock.advance()
 */

const test = require('node:test');
const assert = require('node:assert/strict');

// mousetrap expects a browser-ish global; the fake document below is enough
// for both the legacy engine and the descriptor engine
const doc = {
    tagName: 'DOCUMENT',
    className: '',
    parentNode: null,
    _listeners: {},
    addEventListener(type, handler) {
        (this._listeners[type] = this._listeners[type] || []).push(handler);
    },
    removeEventListener(type, handler) {
        const list = this._listeners[type] || [];
        this._listeners[type] = list.filter((fn) => fn !== handler);
    },
    dispatch(event) {
        const list = this._listeners[event.type] || [];
        for (const handler of list.slice()) {
            handler(event);
        }
    }
};

global.window = { document: doc, navigator: { platform: 'MacIntel' } };
global.document = doc;

const Mousetrap = require('../mousetrap.js');

// plugins reference the bare Mousetrap global, mirroring browser behavior
global.Mousetrap = Mousetrap;

/**
 * clock whose timers only run when advance() is called, so the tests stay
 * fully deterministic and never sleep
 */
class ManualClock {
    constructor() {
        this.time = 0;
        this.timers = new Map();
        this._id = 0;
    }

    setTimeout(fn, delay) {
        const id = ++this._id;
        this.timers.set(id, { fn: fn, at: this.time + delay });
        return id;
    }

    clearTimeout(id) {
        this.timers.delete(id);
    }

    advance(ms) {
        const deadline = this.time + ms;
        for (;;) {
            let next = null;
            for (const [id, timer] of this.timers) {
                if (timer.at <= deadline &&
                    (!next || timer.at < next.at || (timer.at === next.at && id < next.id))) {
                    next = { id: id, fn: timer.fn, at: timer.at };
                }
            }
            if (!next) {
                break;
            }
            this.timers.delete(next.id);
            this.time = next.at;
            next.fn();
        }
        this.time = deadline;
    }
}

/**
 * builds a fresh mousetrap instance on the fake document.  every test gets
 * its own instance because the document listeners are shared
 */
function createMousetrap(options) {
    return new Mousetrap(doc, options);
}

function keyEvent(overrides) {
    return Object.assign({
        type: 'keydown',
        code: null,
        key: null,
        repeat: false,
        isComposing: false,
        shiftKey: false,
        altKey: false,
        ctrlKey: false,
        metaKey: false,
        which: 0,
        keyCode: 0,
        target: { tagName: 'DIV', className: '', parentNode: doc },
        preventDefault() {},
        stopPropagation() {}
    }, overrides);
}

function press(descriptor, overrides) {
    doc.dispatch(keyEvent(Object.assign({
        code: descriptor.code,
        key: descriptor.key
    }, overrides)));
}

function recorder() {
    const calls = [];
    const fn = function(e, bindingOrCombo) {
        // descriptor callbacks receive the binding object, legacy callbacks
        // receive the combo string
        calls.push(bindingOrCombo && typeof bindingOrCombo === 'object' ?
            bindingOrCombo.label : 'legacy');
    };
    fn.calls = calls;
    return fn;
}

// every test creates fresh mousetrap instances on the shared fake document,
// so drop all listeners accumulated by the previous test first
test.beforeEach(() => {
    doc._listeners = {};
});

test('code binding matches the physical key regardless of produced character', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyK' }, log);

    press({ code: 'KeyK', key: 'k' });
    press({ code: 'KeyK', key: 'л' });
    press({ code: 'KeyJ', key: 'k' });

    assert.deepEqual(log.calls, ['code:KeyK', 'code:KeyK']);
});

test('key binding matches the character of the current event', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'key', key: 'k' }, log);

    press({ code: 'KeyK', key: 'k' });
    press({ code: 'KeyK', key: 'K' });
    press({ code: 'KeyJ', key: 'k' });

    assert.deepEqual(log.calls, ['key:k', 'key:k']);
});

test('modifiers must be declared explicitly and match exactly', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyK', modifiers: ['ctrl'] }, log);

    press({ code: 'KeyK', key: 'k' });
    press({ code: 'KeyK', key: 'k' }, { ctrlKey: true });
    press({ code: 'KeyK', key: 'k' }, { ctrlKey: true, shiftKey: true });

    assert.deepEqual(log.calls, ['code:ctrl+KeyK']);
});

test('multi segment sequences support per-segment modifiers', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [
            { key: 'KeyG' },
            { key: 'KeyI', modifiers: ['shift'] }
        ]
    }, log);

    press({ code: 'KeyG', key: 'g' });
    press({ code: 'KeyI', key: 'i' });
    press({ code: 'KeyG', key: 'g' });
    press({ code: 'KeyI', key: 'I' }, { shiftKey: true });

    assert.deepEqual(log.calls, ['code:KeyG code:shift+KeyI']);
});

test('short binding is deferred while a longer sequence is in progress', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    const longLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, longLog);

    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(shortLog.calls, []);
    assert.deepEqual(longLog.calls, []);

    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(shortLog.calls, []);
    assert.deepEqual(longLog.calls, ['code:KeyA code:KeyB']);

    clock.advance(5000);
    assert.deepEqual(shortLog.calls, []);
});

test('deferred short binding fires once the prefix wait elapses', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock, prefixTimeout: 300 });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    clock.advance(299);
    assert.deepEqual(shortLog.calls, []);

    clock.advance(1);
    assert.deepEqual(shortLog.calls, ['code:KeyA']);

    // a late continuation must not start the long sequence anymore
    press({ code: 'KeyB', key: 'b' });
    clock.advance(5000);
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
});

test('per-binding prefixTimeout overrides the instance default', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock, prefixTimeout: 1000 });
    const log = recorder();
    m.bindDescriptor(
        { keyMode: 'code', key: 'KeyA', prefixTimeout: 150 },
        log
    );
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    clock.advance(149);
    assert.deepEqual(log.calls, []);
    clock.advance(1);
    assert.deepEqual(log.calls, ['code:KeyA']);
});

test('mismatch flushes pending short binding and consumes the key once as a new start', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    const cLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());
    m.bindDescriptor({ keyMode: 'code', key: 'KeyC' }, cLog);

    press({ code: 'KeyA', key: 'a' });
    // c does not continue "a b": pending a fires, c is consumed once as a
    // fresh start whose completion waits for the timer (one event, one fire)
    press({ code: 'KeyC', key: 'c' });
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
    assert.deepEqual(cLog.calls, []);

    clock.advance(1000);
    assert.deepEqual(cLog.calls, ['code:KeyC']);

    // nothing ever fires twice
    clock.advance(5000);
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
    assert.deepEqual(cLog.calls, ['code:KeyC']);
});

test('mismatch key that itself starts a sequence continues into that sequence', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    const cdLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyC' }, { key: 'KeyD' }]
    }, cdLog);

    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyC', key: 'c' });
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
    assert.deepEqual(cdLog.calls, []);

    press({ code: 'KeyD', key: 'd' });
    assert.deepEqual(cdLog.calls, ['code:KeyC code:KeyD']);
});

test('unmatched key with no fresh start only settles the pending binding', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyZ', key: 'z' });
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
    clock.advance(5000);
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
});

test('longest matched candidate wins; ties go to the later registration', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const abLog = recorder();
    const abcLog = recorder();
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, abLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }, { key: 'KeyC' }]
    }, abcLog);

    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(abLog.calls, []);

    press({ code: 'KeyC', key: 'c' });
    assert.deepEqual(abcLog.calls, ['code:KeyA code:KeyB code:KeyC']);
    assert.deepEqual(abLog.calls, []);
});

test('key and code bindings competing on the same event: later registration wins once', () => {
    const m1 = createMousetrap({ clock: new ManualClock() });
    const codeLog = recorder();
    const keyLog = recorder();
    m1.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, codeLog);
    m1.bindDescriptor({ keyMode: 'key', key: 'a' }, keyLog);
    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(codeLog.calls, []);
    assert.deepEqual(keyLog.calls, ['key:a']);
});

test('registration order tie break favors the later binding', () => {
    const m2 = createMousetrap({ clock: new ManualClock() });
    const codeLog2 = recorder();
    const keyLog2 = recorder();
    m2.bindDescriptor({ keyMode: 'key', key: 'a' }, keyLog2);
    m2.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, codeLog2);
    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(keyLog2.calls, []);
    assert.deepEqual(codeLog2.calls, ['code:KeyA']);
});

test('a single dom event completes at most one descriptor binding', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const first = recorder();
    const second = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, first);
    m.bindDescriptor({ keyMode: 'key', key: 'a' }, second);

    press({ code: 'KeyA', key: 'a' });
    assert.equal(first.calls.length + second.calls.length, 1);
});

test('auto repeat does not advance a descriptor sequence', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const log = recorder();
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyG' }, { key: 'KeyI' }]
    }, log);

    press({ code: 'KeyG', key: 'g' });
    press({ code: 'KeyG', key: 'g' }, { repeat: true });
    press({ code: 'KeyG', key: 'g' }, { repeat: true });
    assert.deepEqual(log.calls, []);

    press({ code: 'KeyI', key: 'i' });
    assert.deepEqual(log.calls, ['code:KeyG code:KeyI']);
});

test('a held single key with repeat events fires the descriptor binding once', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, log);

    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyA', key: 'a' }, { repeat: true });
    press({ code: 'KeyA', key: 'a' }, { repeat: true });
    assert.deepEqual(log.calls, ['code:KeyA']);
});

test('a stale timer callback arriving after notifyLayoutChange is a no-op', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });

    // capture the raw timer function the way a real setTimeout would hold it
    const staleTimer = Array.from(clock.timers.values())[0].fn;
    m.notifyLayoutChange('layout-2');

    // the engine cancelled it, but if the runtime still delivers it late it
    // must be ignored because its generation is outdated
    staleTimer();
    assert.deepEqual(shortLog.calls, []);

    // and a brand new sequence still behaves normally
    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyB', key: 'b' });
    assert.equal(shortLog.calls.length, 0);
});

test('a stale timer callback arriving after a clock swap is a no-op', () => {
    const oldClock = new ManualClock();
    const newClock = new ManualClock();
    const m = createMousetrap({ clock: oldClock });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    const staleTimer = Array.from(oldClock.timers.values())[0].fn;
    m.setClock(newClock);

    staleTimer();
    assert.deepEqual(shortLog.calls, []);
});

test('repeat handling of the legacy interface is unchanged', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bind('x', log, 'keydown');

    doc.dispatch(keyEvent({ type: 'keydown', which: 88, keyCode: 88, key: 'x', code: 'KeyX' }));
    doc.dispatch(keyEvent({ type: 'keydown', which: 88, keyCode: 88, key: 'x', code: 'KeyX', repeat: true }));
    assert.equal(log.calls.length, 2);
});

test('compositionstart clears pending prefixes and blocks commands until compositionend', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    const longLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, longLog);

    press({ code: 'KeyA', key: 'a' });
    doc.dispatch({ type: 'compositionstart' });

    clock.advance(5000);
    assert.deepEqual(shortLog.calls, []);

    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(longLog.calls, []);

    // a keydown flagged as composing is ignored even without the events
    press({ code: 'KeyA', key: 'a', isComposing: true });
    assert.deepEqual(shortLog.calls, []);

    doc.dispatch({ type: 'compositionend' });
    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(longLog.calls, ['code:KeyA code:KeyB']);
    assert.deepEqual(shortLog.calls, []);
});

test('blur clears pending state but keeps the bindings', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    const longLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, longLog);

    press({ code: 'KeyA', key: 'a' });
    doc.dispatch({ type: 'blur' });
    clock.advance(5000);
    assert.deepEqual(shortLog.calls, []);

    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(longLog.calls, []);

    // bindings survive blur: a fresh sequence still completes
    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(longLog.calls, ['code:KeyA code:KeyB']);
});

test('notifyLayoutChange invalidates pending prefixes and late timers', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'key', key: 'a' }, shortLog);
    m.bindDescriptor({
        keyMode: 'key',
        sequence: [{ key: 'a' }, { key: 'b' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    m.notifyLayoutChange('ru-RU');
    assert.equal(m._descriptorEngine.layoutToken, 'ru-RU');

    // the old timer arrives late but must be a no-op
    clock.advance(5000);
    assert.deepEqual(shortLog.calls, []);

    // old prefix is gone: 'b' no longer completes anything
    press({ code: 'KeyB', key: 'b' });
    assert.deepEqual(shortLog.calls, []);
});

test('code bindings survive a layout change while key bindings follow the event character', () => {
    const clock = new ManualClock();
    // separate instances so code and key bindings can be counted without
    // competing for the single completion allowed per event
    const codeMousetrap = createMousetrap({ clock: clock });
    const keyMousetrap = createMousetrap({ clock: new ManualClock() });
    const codeLog = recorder();
    const keyLog = recorder();
    codeMousetrap.bindDescriptor({ keyMode: 'code', key: 'KeyK' }, codeLog);
    keyMousetrap.bindDescriptor({ keyMode: 'key', key: 'k' }, keyLog);

    press({ code: 'KeyK', key: 'k' });
    assert.equal(codeLog.calls.length, 1);
    assert.equal(keyLog.calls.length, 1);

    codeMousetrap.notifyLayoutChange('ru-RU');
    keyMousetrap.notifyLayoutChange('ru-RU');

    // same physical key now produces a cyrillic character
    press({ code: 'KeyK', key: 'л' });
    assert.equal(codeLog.calls.length, 2);
    assert.equal(keyLog.calls.length, 1);

    // key binding still matches when an event carries its character again
    press({ code: 'KeyJ', key: 'k' });
    assert.equal(keyLog.calls.length, 2);
    assert.equal(codeLog.calls.length, 2);
});

test('swapping the clock invalidates timers scheduled with the previous clock', () => {
    const oldClock = new ManualClock();
    const newClock = new ManualClock();
    const m = createMousetrap({ clock: oldClock });
    const shortLog = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, shortLog);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    m.setClock(newClock);

    // late callback from the previous clock must not settle the pending bind
    oldClock.advance(5000);
    assert.deepEqual(shortLog.calls, []);

    // the new clock has no pending timer either; progress was discarded
    newClock.advance(5000);
    assert.deepEqual(shortLog.calls, []);

    // the instance still works using the new clock
    press({ code: 'KeyA', key: 'a' });
    newClock.advance(1000);
    assert.deepEqual(shortLog.calls, ['code:KeyA']);
});

test('descriptor engine only reacts to keydown events', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, log);

    doc.dispatch(keyEvent({ type: 'keyup', code: 'KeyA', key: 'a' }));
    doc.dispatch(keyEvent({ type: 'keypress', code: 'KeyA', key: 'a', which: 97 }));
    assert.deepEqual(log.calls, []);

    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(log.calls, ['code:KeyA']);
});

test('unbindDescriptor removes the binding and discards related progress', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const log = recorder();
    const descriptor = { keyMode: 'code', key: 'KeyA' };
    m.bindDescriptor(descriptor, log);
    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyA' }, { key: 'KeyB' }]
    }, recorder());

    press({ code: 'KeyA', key: 'a' });
    assert.equal(m.unbindDescriptor(descriptor), true);
    clock.advance(5000);
    assert.deepEqual(log.calls, []);

    press({ code: 'KeyA', key: 'a' });
    press({ code: 'KeyB', key: 'b' });
    assert.equal(m._descriptorEngine.bindings.length, 1);
});

test('reset clears descriptor bindings as well as legacy ones', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, log);
    m.bind('a', log);
    m.reset();

    press({ code: 'KeyA', key: 'a' });
    doc.dispatch(keyEvent({ type: 'keypress', which: 97, keyCode: 97, key: 'a' }));
    assert.deepEqual(log.calls, []);
});

test('invalid descriptors are rejected', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    assert.throws(() => m.bindDescriptor({ keyMode: 'physical', key: 'KeyA' }, () => {}));
    assert.throws(() => m.bindDescriptor({ keyMode: 'code' }, () => {}));
    assert.throws(() => m.bindDescriptor({ keyMode: 'code', key: 'KeyA', modifiers: ['hyper'] }, () => {}));
    assert.throws(() => m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, null));
});

test('legacy string bindings and keypress compatibility keep working alongside descriptors', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const legacyLog = recorder();
    const descriptorLog = recorder();

    m.bind('a', legacyLog);
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, descriptorLog);

    // keydown does not satisfy the keypress based legacy binding, but the
    // descriptor binding fires on the same event
    doc.dispatch(keyEvent({ type: 'keydown', which: 65, keyCode: 65, key: 'a', code: 'KeyA' }));
    assert.deepEqual(legacyLog.calls, []);
    assert.deepEqual(descriptorLog.calls, ['code:KeyA']);

    doc.dispatch(keyEvent({ type: 'keypress', which: 97, keyCode: 97, key: 'a', code: 'KeyA' }));
    assert.deepEqual(legacyLog.calls, ['legacy']);
    assert.equal(descriptorLog.calls.length, 1);
});

test('legacy combination binding still matches modifiers', () => {
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bind('ctrl+a', log);

    doc.dispatch(keyEvent({ type: 'keydown', which: 65, keyCode: 65, key: 'a', code: 'KeyA', ctrlKey: true }));
    assert.deepEqual(log.calls, ['legacy']);
});

test('legacy engine timers do not disturb descriptor state', () => {
    const clock = new ManualClock();
    const m = createMousetrap({ clock: clock });
    const descriptorLog = recorder();
    const legacyLog = recorder();

    m.bindDescriptor({
        keyMode: 'code',
        sequence: [{ key: 'KeyG' }, { key: 'KeyI' }]
    }, descriptorLog);
    m.bind('a', legacyLog);

    press({ code: 'KeyG', key: 'g' });
    doc.dispatch(keyEvent({ type: 'keypress', which: 97, keyCode: 97, key: 'a' }));
    assert.deepEqual(legacyLog.calls, ['legacy']);

    // descriptor sequence is still alive regardless of legacy activity
    press({ code: 'KeyI', key: 'i' });
    assert.deepEqual(descriptorLog.calls, ['code:KeyG code:KeyI']);
});

test('plugin interfaces remain usable (pause wraps stopCallback for both engines)', () => {
    require('../plugins/pause/mousetrap-pause.js');
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindDescriptor({ keyMode: 'code', key: 'KeyA' }, log);

    m.pause();
    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(log.calls, []);

    m.unpause();
    press({ code: 'KeyA', key: 'a' });
    assert.deepEqual(log.calls, ['code:KeyA']);
});

test('global-bind plugin still works for legacy string bindings', () => {
    require('../plugins/global-bind/mousetrap-global-bind.js');
    const m = createMousetrap({ clock: new ManualClock() });
    const log = recorder();
    m.bindGlobal('ctrl+s', log);

    const inputTarget = { tagName: 'INPUT', className: '', parentNode: doc };
    doc.dispatch(keyEvent({
        type: 'keydown', which: 83, keyCode: 83, key: 's', code: 'KeyS',
        ctrlKey: true, target: inputTarget
    }));
    assert.deepEqual(log.calls, ['legacy']);
});
