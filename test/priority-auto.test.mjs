import test from 'node:test';
import assert from 'node:assert/strict';
import priorityAuto from '../lib/priorityAuto.js';

// ---------------------------------------------------------------------------
// Deterministic interleaving helpers
// ---------------------------------------------------------------------------

const tick = () => new Promise(resolve => setImmediate(resolve));

function deferred() {
    let resolve;
    const promise = new Promise(r => { resolve = r; });
    return { promise, resolve };
}

async function waitFor(predicate, message = 'timed out waiting for an interleaving condition') {
    const deadline = Date.now() + 5000;
    while (!predicate()) {
        if (Date.now() > deadline) {
            throw new Error(message);
        }
        await tick();
    }
}

const hasPrefix = (trace, prefix) => trace.some(entry => entry === prefix || entry.startsWith(prefix + ':'));

// ---------------------------------------------------------------------------
// Validation / contract
// ---------------------------------------------------------------------------

test('priorityAuto rejects invalid graphs synchronously before running any task', async () => {
    const started = [];
    const noopGenerator = async function* () {
        started.push('run');
        yield 1;
    };
    const task = overrides => ({ a: { deps: [], priority: 1, run: noopGenerator, ...overrides } });

    assert.throws(
        () => priorityAuto({ a: { deps: ['missing'], priority: 1, run: noopGenerator } }, 1),
        /non-existent dependency `missing`/
    );
    assert.throws(
        () => priorityAuto({
            a: { deps: ['b'], priority: 1, run: noopGenerator },
            b: { deps: ['a'], priority: 1, run: noopGenerator }
        }, 1),
        /recursive dependency/
    );
    assert.throws(() => priorityAuto(task({ priority: NaN }), 1), /invalid priority/);
    assert.throws(() => priorityAuto(task({ priority: Infinity }), 1), /invalid priority/);
    assert.throws(() => priorityAuto(task({ priority: 'high' }), 1), /invalid priority/);
    assert.throws(() => priorityAuto(task({ deps: 'not-an-array' }), 1), /invalid deps/);
    assert.throws(() => priorityAuto(task({ run: null }), 1), /run async generator/);
    for (const badConcurrency of [0, -1, NaN, 1.5, '2']) {
        assert.throws(() => priorityAuto(task(), badConcurrency), /concurrency/);
    }
    assert.deepEqual(started, [], 'no run may be invoked when validation fails');

    // setPriority rejects non-finite values synchronously.
    const api = priorityAuto(task(), 1);
    assert.throws(() => api.setPriority('a', NaN), /finite number/);
    assert.throws(() => api.setPriority('a', -Infinity), /finite number/);
    await api.done;
});

test('empty graph resolves directly with empty aggregates', async () => {
    const api = priorityAuto({}, 1);
    const out = await api.done;
    assert.deepEqual(out, { results: {}, cancelled: [], errors: {} });
    assert.equal(api.setPriority('ghost', 1), false);
    assert.equal(api.cancel('ghost'), false);
});

test('cancelling before the first queue tick removes queued starts and never calls run', async () => {
    let runCalls = 0;
    const api = priorityAuto({
        a: {
            deps: [], priority: 1,
            run: () => {
                runCalls += 1;
                return (async function* () { yield 1; return 'A'; })();
            }
        },
        b: {
            deps: ['a'], priority: 1,
            run: () => {
                runCalls += 1;
                return (async function* () { return 'B'; })();
            }
        }
    }, 1);

    // No tick has run yet: a's start segment is queued, b is waiting on a.
    assert.equal(api.cancel('a'), true);
    assert.equal(api.cancel('a'), false);

    const out = await api.done;
    assert.deepEqual(out.cancelled, ['a', 'b']);
    assert.deepEqual(out.results, {});
    assert.deepEqual(out.errors, {});
    assert.equal(runCalls, 0);
});

// ---------------------------------------------------------------------------
// Headline scheduling rule: priority change at the next checkpoint
// ---------------------------------------------------------------------------

test('urgent reprioritization runs after the active next yields and before the old continuation', async () => {
    const trace = [];
    const lHold = deferred(); // keeps L's first iterator.next() in flight
    const hHold = deferred(); // keeps H's first segment in flight after it starts

    const api = priorityAuto({
        L: {
            deps: [],
            priority: 5,
            run: async function* () {
                trace.push('L:start');
                await lHold.promise;
                trace.push('L:cp1');
                yield 'L-checkpoint-1'; // checkpoint: the first next() settles here
                trace.push('L:resume1');
                yield 'L-checkpoint-2';
                trace.push('L:done');
                return 'L-result'; // only the return value is published
            }
        },
        H: {
            deps: [],
            priority: 9,
            run: async function* () {
                trace.push('H:start');
                await hHold.promise;
                trace.push('H:cp');
                yield 'H-checkpoint';
                trace.push('H:resume');
                return 'H-result';
            }
        }
    }, 1);

    await waitFor(() => trace.includes('L:start'));
    assert.deepEqual(trace, ['L:start']);

    // Switch the focused task to H while L's first next is still unfinished.
    assert.equal(api.setPriority('H', 0), true);
    await tick();
    await tick();
    assert.deepEqual(trace, ['L:start'], 'H cannot start while L owns the single slot');

    // L reaches its first checkpoint; the scheduler must pick reprioritized H
    // before re-enqueuing / running L's continuation.
    lHold.resolve();
    await waitFor(() => trace.includes('H:start'));
    assert.deepEqual(trace, ['L:start', 'L:cp1', 'H:start']);
    assert.ok(trace.indexOf('L:cp1') < trace.indexOf('H:start'));
    assert.ok(!trace.includes('L:resume1'));

    hHold.resolve();
    const out = await api.done;

    assert.deepEqual(trace, [
        'L:start', 'L:cp1', 'H:start', 'H:cp',
        'H:resume', 'L:resume1', 'L:done'
    ]);
    assert.deepEqual(out.results, { L: 'L-result', H: 'H-result' });
    assert.deepEqual(out.cancelled, []);
    assert.deepEqual(out.errors, {});

    // Finished / unknown ids are rejected by the control surface.
    assert.equal(api.setPriority('L', 1), false);
    assert.equal(api.setPriority('missing', 1), false);
    assert.equal(api.cancel('L'), false);
    assert.equal(api.cancel('missing'), false);
});

test('equal-priority initial tasks keep declaration order and yield continuations tail the bucket', async () => {
    const trace = [];
    const tasks = {};
    for (const id of ['t1', 't2', 't3']) {
        tasks[id] = {
            deps: [],
            priority: 0,
            run: async function* () {
                trace.push(id + ':start');
                yield id + ':cp';
                trace.push(id + ':resume');
                return id + ':result';
            }
        };
    }

    const out = await priorityAuto(tasks, 1).done;

    // All three initial segments (declaration order) are dispatched before any
    // post-yield continuation because continuations receive fresh sequence
    // numbers in the stable heap.
    assert.deepEqual(trace, [
        't1:start', 't2:start', 't3:start',
        't1:resume', 't2:resume', 't3:resume'
    ]);
    assert.deepEqual(out.results, {
        t1: 't1:result',
        t2: 't2:result',
        t3: 't3:result'
    });
});

// ---------------------------------------------------------------------------
// Fork / join with dependency results
// ---------------------------------------------------------------------------

test('fork-join starts the join only after every predecessor succeeds and passes their results', async () => {
    const trace = [];
    const ga = deferred();
    const gb = deferred();
    let joinInput = null;

    const api = priorityAuto({
        a: {
            deps: [], priority: 1,
            run: async function* () {
                trace.push('a:start');
                await ga.promise;
                trace.push('a:done');
                return 'A';
            }
        },
        b: {
            deps: [], priority: 1,
            run: async function* () {
                trace.push('b:start');
                await gb.promise;
                trace.push('b:done');
                return 'B';
            }
        },
        join: {
            deps: ['a', 'b'], priority: 1,
            run: async function* (input) {
                trace.push('join:start');
                joinInput = input;
                yield 'join-cp';
                trace.push('join:resume');
                return input.a + '+' + input.b;
            }
        }
    }, 2);

    await waitFor(() => trace.includes('a:start') && trace.includes('b:start'));
    await tick();
    assert.ok(!trace.includes('join:start'), 'join must not be sorted/started while deps pending');

    ga.resolve();
    await waitFor(() => trace.includes('a:done'));
    await tick();
    assert.ok(!trace.includes('join:start'), 'join still waits for b');

    gb.resolve();
    await waitFor(() => trace.includes('join:start'));
    assert.deepEqual(Object.keys(joinInput).sort(), ['a', 'b']);
    assert.equal(joinInput.a, 'A');
    assert.equal(joinInput.b, 'B');

    const out = await api.done;
    assert.equal(out.results.a, 'A');
    assert.equal(out.results.b, 'B');
    assert.equal(out.results.join, 'A+B');
    assert.deepEqual(out.cancelled, []);
    assert.deepEqual(out.errors, {});
    assert.ok(trace.indexOf('join:start') > trace.indexOf('a:done'));
    assert.ok(trace.indexOf('join:start') > trace.indexOf('b:done'));
});

// ---------------------------------------------------------------------------
// Cancellation: branch + transitive successors, shared/sibling survival,
// once-only return() cleanup with gated finally
// ---------------------------------------------------------------------------

test('cancel cancels the branch and transitive successors; shared predecessor and sibling branch finish', async () => {
    const trace = [];
    const sharedGate = deferred();
    const aHold = deferred();       // keeps branchA's current next in flight
    const aFinallyGate = deferred(); // holds branchA's finally cleanup

    const stats = {
        sharedFinally: 0,
        aFactory: 0,
        aFinally: 0,
        AchildFactory: 0,
        joinFactory: 0,
        bFinally: 0,
        BchildFactory: 0
    };

    const tasks = {
        shared: {
            deps: [], priority: 0,
            run: async function* () {
                trace.push('shared:start');
                try {
                    await sharedGate.promise;
                    trace.push('shared:done');
                    return 'S';
                } finally {
                    stats.sharedFinally += 1;
                    trace.push('shared:finally');
                }
            }
        },
        branchA: {
            deps: ['shared'], priority: 1,
            run: () => {
                stats.aFactory += 1; // run() itself (generator instantiation)
                return (async function* () {
                    trace.push('A:start');
                    try {
                        await aHold.promise;
                        trace.push('A:yield');
                        yield 'A-cp';
                        trace.push('A:resume'); // must never happen after cancel
                        return 'A';
                    } finally {
                        stats.aFinally += 1;
                        trace.push('A:finally-start');
                        await aFinallyGate.promise;
                        trace.push('A:finally-end');
                    }
                })();
            }
        },
        Achild: {
            deps: ['branchA'], priority: 1,
            run: () => {
                stats.AchildFactory += 1;
                return (async function* () {
                    trace.push('Achild:start');
                    return 'AC';
                })();
            }
        },
        branchB: {
            deps: ['shared'], priority: 2,
            run: async function* () {
                trace.push('B:start');
                try {
                    yield 'B-cp';
                    trace.push('B:resume');
                    return 'B';
                } finally {
                    stats.bFinally += 1;
                    trace.push('B:finally');
                }
            }
        },
        Bchild: {
            deps: ['branchB'], priority: 2,
            run: () => {
                stats.BchildFactory += 1;
                return (async function* () {
                    trace.push('Bchild:start');
                    return 'BC';
                })();
            }
        },
        join: {
            deps: ['branchA', 'branchB'], priority: 3,
            run: () => {
                stats.joinFactory += 1;
                return (async function* () {
                    trace.push('join:start');
                    return 'J';
                })();
            }
        }
    };

    const api = priorityAuto(tasks, 2);

    await waitFor(() => trace.includes('shared:start'));
    sharedGate.resolve();
    await waitFor(() => trace.includes('A:start') && trace.includes('B:start'));
    await waitFor(() => trace.includes('Bchild:start'));
    await tick();
    assert.equal(stats.AchildFactory, 0);
    assert.equal(stats.joinFactory, 0);

    // First valid cancellation wins; every later cancellation is a no-op false.
    assert.equal(api.cancel('branchA'), true);
    assert.equal(api.cancel('branchA'), false);
    assert.equal(api.cancel('Achild'), false); // already swept as a successor
    assert.equal(api.cancel('join'), false);  // join is a transitive successor too
    assert.equal(api.cancel('ghost'), false);

    await tick();
    assert.equal(stats.aFinally, 0, 'return() must wait for the active next() to settle');

    let doneFired = false;
    api.done.then(() => { doneFired = true; });
    await tick();
    await tick();
    assert.equal(doneFired, false, 'done must wait for finally cleanup to complete');

    // The in-flight next settles at the checkpoint; the scheduler now runs the
    // once-only return() cleanup, whose finally blocks on a controlled gate.
    aHold.resolve();
    await waitFor(() => stats.aFinally === 1);
    assert.ok(trace.includes('A:finally-start'));
    await tick();
    await tick();
    assert.equal(stats.aFinally, 1, 'cleanup return() runs exactly once');
    assert.equal(doneFired, false);

    aFinallyGate.resolve();
    const out = await api.done;

    // Declaration order among the cancelled ids: branchA, Achild, join.
    assert.deepEqual(out.cancelled, ['branchA', 'Achild', 'join']);
    assert.deepEqual(out.results, { shared: 'S', branchB: 'B', Bchild: 'BC' });
    assert.deepEqual(out.errors, {});

    // Cleanup / invocation counts.
    assert.equal(stats.aFactory, 1);
    assert.equal(stats.aFinally, 1);
    assert.equal(stats.AchildFactory, 0, 'not-started successor never calls run');
    assert.equal(stats.joinFactory, 0);
    assert.equal(stats.BchildFactory, 1);
    assert.equal(stats.sharedFinally, 1, 'normally completed generators run finally once');
    assert.equal(stats.bFinally, 1);

    assert.ok(trace.indexOf('A:finally-start') < trace.indexOf('A:finally-end'));
    assert.ok(!trace.includes('A:resume'), 'no next() continues a cancelled generator');
    assert.ok(trace.indexOf('Bchild:start') < trace.indexOf('A:finally-start'),
        'unrelated branch kept progressing while branchA was cancelled');
});

test('cancel of a queued start segment removes it without ever calling run', async () => {
    const trace = [];
    const hold = deferred();
    let t1Factory = 0;

    const api = priorityAuto({
        t0: {
            deps: [], priority: 0,
            run: async function* () {
                trace.push('t0:start');
                await hold.promise;
                trace.push('t0:end');
                return 'T0';
            }
        },
        t1: {
            deps: [], priority: 0,
            run: () => {
                t1Factory += 1;
                return (async function* () {
                    trace.push('t1:RUN');
                    return 'T1';
                })();
            }
        }
    }, 1);

    await waitFor(() => trace.includes('t0:start'));
    // t1's start segment is still in the stable heap behind active t0.
    assert.equal(api.cancel('t1'), true);
    assert.equal(api.cancel('t1'), false);

    hold.resolve();
    const out = await api.done;

    assert.deepEqual(out.cancelled, ['t1']);
    assert.equal(t1Factory, 0);
    assert.ok(!trace.includes('t1:RUN'));
    assert.equal(out.results.t0, 'T0');
    assert.deepEqual(out.errors, {});
});

test('cancel of a suspended checkpoint queues return cleanup behind the active slot', async () => {
    const trace = [];
    const a1 = deferred();
    const bHold = deferred();
    const aFinallyGate = deferred();
    const stats = { aFinally: 0 };

    const api = priorityAuto({
        A: {
            deps: [], priority: 5,
            run: async function* () {
                trace.push('A:start');
                try {
                    await a1.promise;
                    trace.push('A:cp');
                    yield 'A-cp'; // suspended here; continuation is queued after this settles
                    trace.push('A:resume');
                    return 'A';
                } finally {
                    stats.aFinally += 1;
                    trace.push('A:finally-start');
                    await aFinallyGate.promise;
                    trace.push('A:finally-end');
                }
            }
        },
        B: {
            deps: [], priority: 9,
            run: async function* () {
                trace.push('B:start');
                await bHold.promise;
                trace.push('B:end');
                return 'B';
            }
        }
    }, 1);

    await waitFor(() => trace.includes('A:start'));
    assert.equal(api.setPriority('B', 0), true); // B jumps ahead once A yields

    a1.resolve();
    await waitFor(() => trace.includes('B:start'));
    assert.deepEqual(trace, ['A:start', 'A:cp', 'B:start']);

    // A's continuation is queued (generator suspended at the checkpoint) while
    // B owns the single slot. Cancel A: the queued next is dropped and the
    // return cleanup becomes a queue segment that must wait for the slot.
    assert.equal(api.cancel('A'), true);
    assert.equal(api.cancel('A'), false);
    await tick();
    assert.equal(stats.aFinally, 0);

    bHold.resolve();
    await waitFor(() => stats.aFinally === 1);
    assert.ok(trace.includes('A:finally-start'));

    let doneFired = false;
    api.done.then(() => { doneFired = true; });
    await tick();
    assert.equal(doneFired, false);

    aFinallyGate.resolve();
    const out = await api.done;

    assert.deepEqual(out.cancelled, ['A']);
    assert.deepEqual(out.results, { B: 'B' });
    assert.deepEqual(out.errors, {});
    assert.equal(stats.aFinally, 1);
    assert.ok(!trace.includes('A:resume'));
});

// ---------------------------------------------------------------------------
// Dynamic reprioritization of a queued continuation + frame preservation
// ---------------------------------------------------------------------------

test('setPriority re-sorts a queued continuation without rebuilding the generator', async () => {
    const trace = [];
    const l1 = deferred();
    const l2 = deferred();
    const h1 = deferred();

    let lFactoryCalls = 0;
    let lInstances = 0;
    const Lrun = () => {
        lFactoryCalls += 1;
        lInstances += 1;
        return (async function* () {
            let phase = 'initial'; // local frame state across checkpoints
            trace.push('L:start');
            await l1.promise;
            phase = 'before-cp1';
            trace.push('L:cp1');
            yield 'cp1';
            trace.push('L:resume1:' + phase);
            phase = 'after-cp1';
            await l2.promise;
            trace.push('L:cp2');
            yield 'cp2';
            trace.push('L:resume2');
            return phase + ':final';
        })();
    };
    const Hrun = async function* () {
        trace.push('H:start');
        await h1.promise;
        trace.push('H:cp');
        yield 'hcp';
        trace.push('H:resume');
        return 'H';
    };

    const api = priorityAuto({
        L: { deps: [], priority: 5, run: Lrun },
        H: { deps: [], priority: 9, run: Hrun }
    }, 1);

    await waitFor(() => trace.includes('L:start'));
    assert.equal(api.setPriority('H', 0), true);

    l1.resolve();
    await waitFor(() => trace.includes('H:start'));
    assert.ok(trace.includes('L:cp1'));
    assert.ok(!hasPrefix(trace, 'L:resume1'), 'L continuation is queued behind H');

    // Reprioritize the QUEUED continuation of the suspended L generator.
    assert.equal(api.setPriority('L', 0), true);

    h1.resolve();
    await waitFor(() => hasPrefix(trace, 'L:resume1'));
    await tick();
    assert.ok(!trace.includes('H:resume'),
        'at equal priority the earlier-enqueued L continuation precedes H continuation');

    l2.resolve();
    const out = await api.done;

    // The frame variable survived both yields and the reprioritization.
    assert.equal(out.results.L, 'after-cp1:final');
    assert.equal(out.results.H, 'H');
    assert.equal(lFactoryCalls, 1);
    assert.equal(lInstances, 1, 'generator must not be rebuilt by setPriority');
    assert.deepEqual(out.cancelled, []);
    assert.deepEqual(out.errors, {});

    const lResume1 = trace.findIndex(e => e.startsWith('L:resume1'));
    const lResume2 = trace.indexOf('L:resume2');
    assert.ok(trace.indexOf('H:start') < lResume1);
    assert.ok(lResume1 < trace.indexOf('H:resume'));
    assert.ok(trace.indexOf('H:resume') < lResume2);
});

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------

test('cleanup (finally) exceptions are kept in errors as the original exception', async () => {
    const trace = [];
    const hold = deferred();
    const cleanupError = new Error('finally boom');
    let yFactory = 0;

    const api = priorityAuto({
        x: {
            deps: [], priority: 0,
            run: async function* () {
                trace.push('x:start');
                try {
                    await hold.promise;
                    yield 'x-cp';
                    return 'x';
                } finally {
                    throw cleanupError;
                }
            }
        },
        y: {
            deps: ['x'], priority: 0,
            run: () => {
                yFactory += 1;
                return (async function* () { return 'Y'; })();
            }
        }
    }, 1);

    await waitFor(() => trace.includes('x:start'));
    assert.equal(api.cancel('x'), true);
    hold.resolve();

    const out = await api.done;
    assert.equal(out.errors.x, cleanupError, 'the original cleanup exception is preserved');
    assert.deepEqual(out.cancelled, ['x', 'y']);
    assert.equal(yFactory, 0);
    assert.deepEqual(out.results, {});
});

test('normal run exceptions are stored verbatim and cancel their successors', async () => {
    const trace = [];
    const gate = deferred();
    const runError = new Error('run boom');

    const api = priorityAuto({
        boom: {
            deps: [], priority: 0,
            run: async function* () {
                trace.push('boom:start');
                await gate.promise;
                trace.push('boom:throw');
                throw runError;
            }
        },
        child: {
            deps: ['boom'], priority: 0,
            run: async function* () {
                trace.push('child:RUN');
                return 'child';
            }
        },
        okay: {
            deps: [], priority: 0,
            run: async function* () {
                trace.push('okay:start');
                return 'okay';
            }
        }
    }, 2);

    await waitFor(() => trace.includes('boom:start') && trace.includes('okay:start'));
    gate.resolve();

    const out = await api.done;
    assert.equal(out.errors.boom, runError);
    assert.deepEqual(out.cancelled, ['child']);
    assert.equal(out.results.okay, 'okay');
    assert.equal(out.results.boom, undefined);
    assert.equal(out.results.child, undefined);
    assert.ok(!trace.includes('child:RUN'));
});

test('a late next result after cancellation is discarded and never unlocks dependents', async () => {
    const hold = deferred();
    let childFactory = 0;

    const api = priorityAuto({
        late: {
            deps: [], priority: 0,
            run: async function* () {
                await hold.promise; // cancellation is decided while this next is in flight
                return 'late-value'; // the next settles with a normal return afterwards
            }
        },
        child: {
            deps: ['late'], priority: 0,
            run: () => {
                childFactory += 1;
                return (async function* () { return 'child'; })();
            }
        }
    }, 1);

    await tick();
    assert.equal(api.cancel('late'), true);
    hold.resolve();

    const out = await api.done;
    assert.deepEqual(out.cancelled, ['late', 'child']);
    assert.equal(out.results.late, undefined, 'late return value is not published');
    assert.equal(out.results.child, undefined);
    assert.equal(childFactory, 0);
    assert.deepEqual(out.errors, {});
});

// ---------------------------------------------------------------------------
// Concurrency
// ---------------------------------------------------------------------------

test('concurrency limits simultaneous next operations; excess segments wait in the queue', async () => {
    const trace = [];
    const gates = [deferred(), deferred(), deferred()];
    const tasks = {};
    for (const [i, id] of ['t0', 't1', 't2'].entries()) {
        tasks[id] = {
            deps: [], priority: 0,
            run: async function* () {
                trace.push(id + ':start');
                await gates[i].promise;
                trace.push(id + ':finish');
                return id;
            }
        };
    }

    const api = priorityAuto(tasks, 2);

    await waitFor(() => trace.includes('t0:start') && trace.includes('t1:start'));
    await tick();
    assert.deepEqual(trace, ['t0:start', 't1:start']);
    assert.ok(!trace.includes('t2:start'));

    gates[0].resolve(); // frees one of the two slots
    await waitFor(() => trace.includes('t2:start'));
    assert.deepEqual(trace, ['t0:start', 't1:start', 't0:finish', 't2:start']);

    gates[1].resolve();
    gates[2].resolve();
    const out = await api.done;
    assert.deepEqual(out.results, { t0: 't0', t1: 't1', t2: 't2' });
    assert.deepEqual(out.cancelled, []);
    assert.deepEqual(out.errors, {});
});
