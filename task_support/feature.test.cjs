'use strict';

/**
 * Feature tests for the explicit recognition graph and pending emission
 * lifecycle.
 *
 * Run with: node --test task_support/feature.test.cjs
 *
 * Everything runs on the source bundle loaded into a vm context with a
 * manual clock and synthetic input objects; no touch device, browser or
 * third-party gesture framework is involved.
 */

const test = require('node:test');
const assert = require('node:assert/strict');

const harness = require('./harness.cjs');

function boot() {
    const loaded = harness.loadHammer();
    return {
        Hammer: loaded.Hammer,
        clock: loaded.clock
    };
}

function nodesOf(error) {
    // error data is created in the bundle's vm realm; copy it out before
    // comparing so deepStrictEqual does not trip over the array prototype
    return JSON.parse(JSON.stringify(error.nodes));
}

const START = 1;
const MOVE = 2;
const END = 4;
const CANCEL = 8;
const BEGAN = 2;
const CHANGED = 4;
const ENDED = 8;
const FAILED = 32;

function input(eventType, extra) {
    const data = {
        eventType,
        pointers: [],
        changedPointers: [],
        distance: 0,
        deltaTime: 0,
        timeStamp: 0
    };
    if (extra) {
        Object.keys(extra).forEach((key) => {
            data[key] = extra[key];
        });
    }
    return data;
}

/**
 * Recognizer whose process() returns pre-scripted states. The recognizer
 * state is never changed by the harness itself, so tests can control exactly
 * when a recognizer satisfies its own conditions.
 */
function scripted(Hammer, event) {
    const Scripted = harness.ScriptedRecognizer(Hammer.Recognizer, {event});
    return new Scripted();
}

function managerWith(Hammer, specs) {
    const manager = harness.makeManager(Hammer);
    const recognizers = {};
    specs.forEach((event) => {
        recognizers[event] = scripted(Hammer, event);
        manager.add(recognizers[event]);
    });
    const events = [];
    manager.on(specs.join(' '), (event) => events.push(event.type));
    return {manager, recognizers, events};
}

test('configureRecognitionGraph rejects unknown recognizers with concrete nodes and keeps config', () => {
    const {Hammer} = boot();
    const {manager, recognizers} = managerWith(Hammer, ['a', 'b']);

    // establish a working graph first
    assert.equal(manager.configureRecognitionGraph({
        simultaneous: [['a', 'b']],
        requiresFailure: [['a', 'b']]
    }).name, 'RecognitionGraphError');

    assert.equal(manager.configureRecognitionGraph({
        requiresFailure: [['a', 'b']]
    }), null);
    const before = manager.recognitionGraph;

    const unknown = manager.configureRecognitionGraph({
        simultaneous: [['a', 'nope']],
        requiresFailure: []
    });
    // errors come from the bundle's vm realm, so check their contract rather
    // than identity against the host realm's Error
    assert.ok(unknown, 'returns an error object');
    assert.equal(unknown.name, 'RecognitionGraphError');
    assert.deepEqual(nodesOf(unknown), ['a', 'nope']);
    assert.match(unknown.message, /nope/);

    // failed call has zero side effects on the active configuration
    assert.equal(manager.recognitionGraph, before);
    assert.equal(manager.getPendingEmissions().length, 0);

    // the previous graph still governs recognitions
    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.equal(manager.getPendingEmissions().length, 1);
});

test('configureRecognitionGraph rejects directed cycles and reports the nodes', () => {
    const {Hammer} = boot();
    const {manager} = managerWith(Hammer, ['a', 'b', 'c']);

    const cycle = manager.configureRecognitionGraph({
        requiresFailure: [['a', 'b'], ['b', 'c'], ['c', 'a']]
    });
    assert.ok(cycle, 'returns an error object');
    assert.equal(cycle.name, 'RecognitionGraphError');
    assert.deepEqual(nodesOf(cycle), ['a', 'b', 'c', 'a']);
    assert.match(cycle.message, /cycle/);
    assert.equal(manager.recognitionGraph, null);

    const selfCycle = manager.configureRecognitionGraph({
        requiresFailure: [['a', 'a']]
    });
    assert.ok(selfCycle, 'returns an error object');
    assert.deepEqual(nodesOf(selfCycle), ['a', 'a']);
});

test('configureRecognitionGraph rejects a pair declared both simultaneous and requiresFailure', () => {
    const {Hammer} = boot();
    const {manager} = managerWith(Hammer, ['a', 'b']);

    const conflict = manager.configureRecognitionGraph({
        simultaneous: [['a', 'b']],
        requiresFailure: [['b', 'a']]
    });
    assert.ok(conflict, 'returns an error object');
    assert.equal(conflict.name, 'RecognitionGraphError');
    assert.deepEqual(nodesOf(conflict), ['a', 'b']);
    assert.match(conflict.message, /both simultaneous and requiresFailure/);
    assert.equal(manager.recognitionGraph, null);
});

test('legacy recognizeWith/requireFailure/timers are untouched while graph mode is off', () => {
    const {Hammer, clock} = boot();
    const manager = harness.makeManager(Hammer);

    const pan = new Hammer.Pan({event: 'drag', threshold: 1});
    const swipe = new Hammer.Swipe({event: 'swipe'});
    const tap = new Hammer.Tap({event: 'tap'});
    const doubletap = new Hammer.Tap({event: 'doubletap', taps: 2});
    manager.add([pan, swipe, tap, doubletap]);

    // legacy APIs keep their implicit bidirectional links
    pan.recognizeWith(swipe);
    assert.equal(swipe.canRecognizeWith(pan), true);
    tap.requireFailure(doubletap);
    assert.equal(doubletap.requireFail.length, 1);

    const emitted = [];
    manager.on('drag swipe tap doubletap', (event) => emitted.push(event.type));

    // a single tap is only emitted after the multitap interval expires
    const pointer = {clientX: 0, clientY: 0, identifier: 1};
    manager.recognize(input(START, {pointers: [pointer], isFirst: true}));
    manager.recognize(input(END, {pointers: [pointer], isFinal: true, deltaTime: 5, timeStamp: 5}));
    assert.deepEqual(emitted, []);
    clock.advance(500);
    assert.deepEqual(emitted, ['tap']);
    manager.destroy();
});

test('directed requirement holds A while B can still succeed, releases on explicit failure', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);

    assert.equal(manager.configureRecognitionGraph({
        requiresFailure: [['a', 'b']]
    }), null);

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, [], 'A must not emit while B is still possible');
    assert.equal(manager.getPendingEmissions().length, 1);
    assert.equal(manager.getPendingEmissions()[0].recognizer, recognizers.a);

    // A continues its own gesture; the emission stays held
    recognizers.a.scriptNext([CHANGED]);
    manager.recognize(input(MOVE));
    assert.deepEqual(events, []);
    assert.equal(manager.getPendingEmissions().length, 1);

    // B explicitly fails on the final input -> A is released
    recognizers.b.scriptNext([FAILED]);
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['a']);
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});

test('a successful B cancels the held emission of A instead of releasing it', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);
    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.equal(manager.getPendingEmissions().length, 1);

    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(MOVE));
    assert.deepEqual(events, ['b'], 'B emits, A must be cancelled');
    assert.equal(manager.getPendingEmissions().length, 0);
    assert.equal(recognizers.a.state, FAILED, 'a held emission is cancelled');

    // a later cycle of A must not resurrect the cancelled emission
    recognizers.a.scriptNext([CHANGED]);
    manager.recognize(input(MOVE));
    assert.deepEqual(events, ['b']);
    manager.destroy();
});

test('diamond dependencies release only after all requirements failed explicitly', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b', 'c']);

    assert.equal(manager.configureRecognitionGraph({
        simultaneous: [['a', 'b']],
        requiresFailure: [['a', 'c'], ['b', 'c']]
    }), null);

    recognizers.a.scriptNext([BEGAN]);
    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, [], 'neither a nor b may emit while c is possible');
    assert.equal(manager.getPendingEmissions().length, 2);

    recognizers.c.scriptNext([FAILED]);
    recognizers.a.scriptNext([ENDED]);
    recognizers.b.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['a', 'b']);
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});

test('directed chain: release propagates only through explicit failures', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b', 'c']);
    manager.configureRecognitionGraph({requiresFailure: [['a', 'b'], ['b', 'c']]});

    recognizers.a.scriptNext([BEGAN]);
    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, []);
    assert.equal(manager.getPendingEmissions().length, 2);

    // c fails -> b's requirement is satisfied and b can emit; a waits for b
    // to finish, and b's success then cancels a (it can no longer fail).
    recognizers.c.scriptNext([FAILED]);
    recognizers.b.scriptNext([ENDED]);
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['b'], 'b releases; a is cancelled once b succeeds');
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});

test('explicit graph mode does not layer legacy bidirectional requireFailure links', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);

    // legacy relation: a requires b to fail (creates both directions)
    recognizers.a.requireFailure(recognizers.b);
    assert.equal(recognizers.b.requireFail.length, 1);

    // enabling graph mode with only a simultaneous pair must ignore that
    // legacy relation entirely: A emits immediately.
    assert.equal(manager.configureRecognitionGraph({
        simultaneous: [['a', 'b']],
        requiresFailure: []
    }), null);

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, ['a']);
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});

test('a config error does not change the graph in effect for later input', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);

    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});

    const failed = manager.configureRecognitionGraph({
        requiresFailure: [['a', 'b'], ['b', 'a']]
    });
    assert.ok(failed, 'returns an error object');

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, []);
    assert.equal(manager.getPendingEmissions().length, 1);

    recognizers.b.scriptNext([FAILED]);
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['a'], 'previous configuration still works');
    manager.destroy();
});

test('mid-gesture reconfiguration affects only the next touch group', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);

    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});
    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.equal(manager.getPendingEmissions().length, 1);
    const snapshot = manager.session.graphSnapshot;
    assert.ok(snapshot.depends[recognizers.a.id]);

    // switch rules while the group is alive
    assert.equal(manager.configureRecognitionGraph({
        simultaneous: [['a', 'b']],
        requiresFailure: []
    }), null);

    // the running group keeps its snapshot: the held emission still waits
    assert.equal(manager.session.graphSnapshot, snapshot);
    assert.equal(manager.getPendingEmissions().length, 1);

    recognizers.b.scriptNext([FAILED]);
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['a'], 'old snapshot resolves the old group');

    // the next group uses the new graph: A emits immediately
    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, ['a', 'a']);
    assert.equal(manager.session.graphSnapshot.depends[recognizers.a.id], undefined);
    manager.destroy();
});

test('removing the awaited recognizer cancels and cleans the pending emission', () => {
    const {Hammer, clock} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);
    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.equal(manager.getPendingEmissions().length, 1, 'A is held');
    assert.deepEqual(events, []);

    // removal is NOT an explicit failure: nothing may emit
    manager.remove(recognizers.b);
    assert.deepEqual(events, [], 'removal must not release A');
    assert.equal(manager.getPendingEmissions().length, 0, 'pending entry cleaned');
    assert.equal(recognizers.a.state, FAILED, 'the dependent emission is cancelled');

    // finishing the group must not emit either
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, []);
    clock.advance(1000);
    assert.deepEqual(events, []);
    manager.destroy();
});

test('a late tap timer from an older touch group cannot fire into a new graph', () => {
    const {Hammer, clock} = boot();
    const manager = harness.makeManager(Hammer);
    const tap = new Hammer.Tap({event: 'tap', interval: 100});
    manager.add([tap]);
    const events = [];
    manager.on('tap', (event) => events.push(event.type));

    manager.configureRecognitionGraph({simultaneous: []});

    const first = {clientX: 0, clientY: 0, identifier: 1};
    const second = {clientX: 0, clientY: 0, identifier: 2};

    // group 1: START schedules the delayed failure timer
    manager.recognize(input(START, {pointers: [first], isFirst: true}));
    assert.equal(clock.pending().length, 1);

    // group 2 begins before the timer of group 1 fires
    manager.recognize(input(START, {pointers: [second], isFirst: true}));

    // switching the rule set now must not be affected by the late callback
    manager.configureRecognitionGraph({simultaneous: []});
    clock.advance(500);
    assert.deepEqual(events, [], 'late timer of the old group is dropped');
    assert.equal(tap.state, FAILED, 'the old timer did not leave the new group pending');

    // the new group can still recognise and emit normally
    manager.recognize(input(END, {
        pointers: [second],
        isFinal: true,
        deltaTime: 10,
        timeStamp: 10
    }));
    assert.deepEqual(events, ['tap']);
    manager.destroy();
});

test('a press timer does not fire after the manager is destroyed', () => {
    const {Hammer, clock} = boot();
    const manager = harness.makeManager(Hammer);
    const press = new Hammer.Press({event: 'press', time: 100});
    manager.add([press]);
    const events = [];
    manager.on('press', (event) => events.push(event.type));

    manager.configureRecognitionGraph({simultaneous: []});
    const pointer = {clientX: 0, clientY: 0, identifier: 1};
    manager.recognize(input(START, {pointers: [pointer], isFirst: true}));
    assert.equal(clock.pending().length, 1);

    manager.destroy();
    assert.equal(manager.getPendingEmissions().length, 0);
    clock.advance(1000);
    assert.deepEqual(events, [], 'no pending event after destroy');
});

test('a delayed failure timer releases the held emission of the same group only', () => {
    const {Hammer, clock} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);
    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});

    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, []);
    assert.equal(manager.getPendingEmissions().length, 1);

    // b's explicit failure arrives through its own delayed timer
    recognizers.b.timerState(FAILED, 50);
    clock.advance(49);
    assert.deepEqual(events, [], 'not yet failed');
    clock.advance(1);
    assert.deepEqual(events, ['a'], 'explicit failure releases the held emission');
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});

test('simultaneous pairs allow both recognizers to run in one group', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);

    manager.configureRecognitionGraph({simultaneous: [['a', 'b']]});

    recognizers.a.scriptNext([BEGAN]);
    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, ['a', 'b']);
    manager.destroy();
});

test('a requiresFailure pair lets both recognizers run so B can fail while A waits', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b']);
    manager.configureRecognitionGraph({requiresFailure: [['a', 'b']]});

    // A satisfies its own conditions, B remains possible
    recognizers.a.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, []);
    assert.equal(manager.getPendingEmissions().length, 1, 'A waits for B');

    // B is still allowed to run in the same group while A waits (the
    // requirement pair must not exclude it from the simultaneous set).
    recognizers.b.scriptNext([CHANGED]);
    manager.recognize(input(MOVE));
    assert.deepEqual(events, ['b'], 'B runs and emits while A waits');
    assert.equal(manager.getPendingEmissions().length, 0, 'B succeeding cancels A');
    manager.destroy();
});

test('two rule sets can be switched on one manager and one element', () => {
    const {Hammer} = boot();
    const {manager, recognizers, events} = managerWith(Hammer, ['a', 'b', 'c']);

    const ruleSetOne = {
        simultaneous: [['a', 'b']],
        requiresFailure: [['a', 'c']]
    };
    const ruleSetTwo = {
        simultaneous: [],
        requiresFailure: [['b', 'c']]
    };

    assert.equal(manager.configureRecognitionGraph(ruleSetOne), null);

    // a and b run together; a waits for c, b emits immediately
    recognizers.a.scriptNext([BEGAN]);
    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, ['b']);
    assert.equal(manager.getPendingEmissions().length, 1, 'a waits for c under set one');

    // c fails on the final input; a is released
    recognizers.c.scriptNext([FAILED]);
    recognizers.a.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['b', 'a']);

    // switch to the second rule set for the next gesture
    assert.equal(manager.configureRecognitionGraph(ruleSetTwo), null);

    // second gesture under rule set two (b requires c to fail; a is not
    // related to anything and stays out of this component)
    recognizers.b.scriptNext([BEGAN]);
    manager.recognize(input(START));
    assert.deepEqual(events, ['b', 'a']);
    assert.equal(manager.getPendingEmissions().length, 1, 'b waits for c under set two');
    assert.equal(
        manager.getPendingEmissions()[0].recognizer,
        recognizers.b,
        'rule set two applies to the new group'
    );

    recognizers.c.scriptNext([FAILED]);
    recognizers.b.scriptNext([ENDED]);
    manager.recognize(input(END, {isFinal: true}));
    assert.deepEqual(events, ['b', 'a', 'b']);
    manager.destroy();
});

test('recognizer subclasses keep their extension points', () => {
    const {Hammer} = boot();
    const manager = harness.makeManager(Hammer);

    // custom recognizer keeps the documented Recognizer subclass contract:
    // process() returns a state and emit() sends events through the manager
    function CustomRecognizer() {
        Hammer.Recognizer.apply(this, arguments);
        this.armed = false;
    }
    Hammer.inherit(CustomRecognizer, Hammer.Recognizer, {
        defaults: {event: 'custom'},
        process: function() {
            return this.armed ? Hammer.STATE_ENDED : Hammer.STATE_BEGAN;
        },
        emit: function(inputData) {
            this.manager.emit(this.options.event, inputData);
        }
    });

    const custom = new CustomRecognizer();
    const wait = scripted(Hammer, 'wait');
    manager.add([custom, wait]);
    const events = [];
    manager.on('custom wait', (event) => events.push(event.type));

    manager.configureRecognitionGraph({requiresFailure: [['custom', 'wait']]});

    custom.armed = true;
    // wait is still possible (it does not emit or fail), so custom is held
    wait.scriptNext([1]);
    manager.recognize(input(START));
    assert.deepEqual(events, [], 'custom emission held by the graph');
    assert.equal(manager.getPendingEmissions().length, 1);
    assert.equal(manager.getPendingEmissions()[0].recognizer, custom);

    // wait explicitly fails: custom is released through its own emit()
    wait.scriptNext([FAILED]);
    manager.recognize(input(MOVE));
    assert.deepEqual(events, ['custom']);
    assert.equal(manager.getPendingEmissions().length, 0);
    manager.destroy();
});
