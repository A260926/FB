import priorityQueue from './priorityQueue.js'

/**
 * Schedules a fixed graph of checkpointed preview tasks on top of the
 * stable {@link priorityQueue} and the shared queue lifecycle.
 *
 * Each task is described by `{ deps, priority, run }`, where `run` is an
 * async generator function receiving an object of the completed results of
 * its dependencies. A `yield` is a pausable checkpoint: the scheduler advances
 * the generator one `next()` segment at a time and only the final `return`
 * value is published into `results` and used to unlock successors.
 *
 * Every queue item is one generator operation (`next()` for a start /
 * checkpoint continuation, or `return()` for cancellation cleanup), so the
 * queue's concurrency limit counts exactly the concurrent iterator operations
 * and its stable heap provides ascending priority with declaration / enqueue
 * order as the tie-breaker. Dependency waiting never enqueues an item and
 * therefore never occupies a slot.
 *
 * @name priorityAuto
 * @static
 * @memberOf module:ControlFlow
 * @method
 * @param {Object.<string, {deps: string[], priority: number, run: Function}>} tasks
 *      Tasks keyed by id, in declaration order.
 * @param {number} [concurrency=tasks.length]
 *      Maximum number of concurrent `iterator.next()` / `iterator.return()`
 *      operations. Must be a positive integer (or `Infinity`).
 * @returns {{done: Promise<{results: Object, cancelled: string[], errors: Object}>,
 *      setPriority: Function, cancel: Function}}
 * @example
 *
 * const { done, setPriority, cancel } = priorityAuto({
 *   assets: {
 *     deps: [],
 *     priority: 5,
 *     async *run() {
 *       yield 'loading assets';            // checkpoint
 *       return { assets: true };           // only the return value is a result
 *     }
 *   },
 *   render: {
 *     deps: ['assets'],
 *     priority: 2,
 *     async *run(results) {
 *       yield 'rendering';
 *       return 'rendered ' + JSON.stringify(results.assets);
 *     }
 *   }
 * }, 2);
 *
 * setPriority('render', 0);   // reprioritise a queued / unfinished task
 * cancel('assets');           // cancel the task and every transitive successor
 *
 * const { results, cancelled, errors } = await done;
 */
export default function priorityAuto(tasks, concurrency) {
    const { ids, depsById, priorityById, runById, dependents } = validateGraph(tasks, concurrency);

    const records = new Map();
    for (const id of ids) {
        records.set(id, {
            id,
            deps: depsById[id],
            priority: priorityById[id],
            run: runById[id],
            // 'waiting' | 'ready-queued' | 'step-queued' | 'running-next'
            // | 'cleanup-queued' | 'running-return'
            // | 'succeeded' | 'failed' | 'cancelled'
            status: 'waiting',
            remaining: depsById[id].length,
            input: null,
            generator: null,
            // heap node currently representing this task's queued segment
            node: null,
            cleanupState: 'none', // 'none' | 'queued' | 'running' | 'done'
            cancelRequested: false
        });
    }

    const results = new Map();
    const errors = new Map();
    const cancelledSet = new Set();

    let resolveDone;
    const done = new Promise(resolve => {
        resolveDone = resolve;
    });
    let finished = false;

    // One queue item == one in-flight iterator operation. The worker only
    // executes the operation; state transitions happen in the item's
    // completion callback, which runs inside the queue's own drain lifecycle
    // after its slot has been released.
    const q = priorityQueue(async function segmentWorker(seg) {
        const rec = records.get(seg.id);
        if (!rec) {
            return { op: seg.op, ok: false, error: new Error('priorityAuto: unknown task `' + seg.id + '`') };
        }
        beginSegment(rec, seg);

        if (seg.op === 'return') {
            try {
                await rec.generator.return();
                return { op: 'return', ok: true };
            } catch (error) {
                // A rejecting `return()` (typically a throwing `finally`) is
                // surfaced by settleCleanup and kept in `errors`.
                return { op: 'return', ok: false, error };
            }
        }

        try {
            if (rec.generator === null) {
                rec.input = buildDependencyInput(rec, results);
                rec.generator = rec.run(rec.input);
            }
            const iterResult = await rec.generator.next();
            return {
                op: 'next',
                ok: true,
                value: iterResult.value,
                done: iterResult.done
            };
        } catch (error) {
            return { op: 'next', ok: false, error };
        }
    }, resolveConcurrency(concurrency, ids.length));

    // ------------------------------------------------------------------
    // Public control surface
    // ------------------------------------------------------------------

    function setPriority(id, priority) {
        if (!Number.isFinite(priority)) {
            throw new TypeError('priorityAuto.setPriority: priority must be a finite number');
        }
        const rec = records.get(id);
        if (!rec || isTerminal(rec.status)) {
            return false;
        }
        // Record immediately so the next segment this task enqueues uses it.
        rec.priority = priority;

        // A segment still sitting in the stable heap must re-enter sorting.
        // Mutate its priority in place and rebuild the heap while preserving
        // each node's pushCount, so equal-priority tie-breaks keep the order
        // in which segments entered the ready queue.
        const node = rec.node;
        if (node && q._tasks.heap.indexOf(node) !== -1) {
            node.priority = priority;
            rebuildHeap(q._tasks);
        }
        return true;
    }

    function cancel(id) {
        const rec = records.get(id);
        if (!rec || rec.cancelRequested || isTerminal(rec.status)) {
            return false;
        }
        cancelBranch(id);
        checkDone();
        return true;
    }

    // ------------------------------------------------------------------
    // Scheduling / state machine
    // ------------------------------------------------------------------

    function beginSegment(rec, seg) {
        // The node has been shifted out of the heap by the queue process.
        rec.node = null;
        if (seg.op === 'return') {
            rec.cleanupState = 'running';
            rec.status = 'running-return';
        } else {
            rec.status = 'running-next';
        }
    }

    function pushSegment(rec, seg) {
        q.push(seg, rec.priority, (err, outcome) => {
            handleSegmentSettled(seg, err, outcome);
        });
        // q.push creates the heap node synchronously; keep a reference so
        // setPriority / cancel can re-sort or remove the exact queued item.
        const node = q._tasks.heap.find(candidate => candidate.data === seg);
        rec.node = node || null;
    }

    function enqueueStart(rec) {
        rec.status = 'ready-queued';
        pushSegment(rec, { id: rec.id, op: 'next' });
    }

    function enqueueCheckpointContinuation(rec) {
        rec.status = 'step-queued';
        pushSegment(rec, { id: rec.id, op: 'next' });
    }

    function enqueueCleanup(rec) {
        if (rec.cleanupState !== 'none') {
            return;
        }
        rec.cleanupState = 'queued';
        rec.status = 'cleanup-queued';
        pushSegment(rec, { id: rec.id, op: 'return' });
    }

    function handleSegmentSettled(seg, err, outcome) {
        const rec = records.get(seg.id);
        if (!rec) {
            return;
        }
        if (err) {
            outcome = { op: seg.op, ok: false, error: err };
        }
        if (seg.op === 'return') {
            settleCleanup(rec, outcome);
        } else {
            settleNext(rec, outcome);
        }
    }

    function settleNext(rec, outcome) {
        // Cancellation was decided while this segment was in flight. The
        // settlement is stale: never publish its value/error and never unlock
        // successors; drive the single `return()` cleanup instead.
        if (rec.cancelRequested) {
            enqueueCleanup(rec);
            checkDone();
            return;
        }

        if (!outcome.ok) {
            failTask(rec, outcome.error);
            return;
        }

        if (outcome.done) {
            succeedTask(rec, outcome.value);
            return;
        }

        // A `yield` checkpoint: the generator is suspended and its local
        // frame is intact. Re-enter the priority queue as a fresh segment;
        // its new pushCount places it at the tail of its priority bucket.
        enqueueCheckpointContinuation(rec);
        checkDone();
    }

    function settleCleanup(rec, outcome) {
        rec.cleanupState = 'done';
        if (!outcome.ok) {
            // Cleanup (e.g. a throwing `finally`) is a real exception and is
            // retained even though the task itself was cancelled.
            errors.set(rec.id, outcome.error);
        }
        rec.status = 'cancelled';
        checkDone();
    }

    function succeedTask(rec, value) {
        rec.status = 'succeeded';
        results.set(rec.id, value);

        for (const dependentId of dependents.get(rec.id) || []) {
            const dependent = records.get(dependentId);
            if (!dependent || dependent.status !== 'waiting') {
                continue;
            }
            dependent.remaining -= 1;
            if (dependent.remaining === 0) {
                // Every predecessor has succeeded; the task now enters the
                // sorting queue for the first time.
                enqueueStart(dependent);
            }
        }
        checkDone();
    }

    function failTask(rec, error) {
        rec.status = 'failed';
        errors.set(rec.id, error);
        // The failed task itself is recorded in `errors`; all transitive
        // successors are cancelled through the same branch path as cancel().
        cancelBranch(rec.id);
        checkDone();
    }

    function cancelBranch(rootId) {
        const reachable = collectReachable(rootId, dependents);
        // Apply in declaration order so the resulting state transitions are
        // deterministic even when branches share successors.
        for (const id of ids) {
            if (!reachable.has(id)) {
                continue;
            }
            const rec = records.get(id);
            if (!rec || rec.cancelRequested || isTerminal(rec.status)) {
                continue;
            }
            rec.cancelRequested = true;
            cancelledSet.add(id);
            applyCancellation(rec);
        }
    }

    function applyCancellation(rec) {
        switch (rec.status) {
        case 'waiting':
            // Never became ready: run was never called and no cleanup exists.
            rec.status = 'cancelled';
            break;

        case 'ready-queued':
        case 'step-queued': {
            // Drop the pending segment so its callback can never publish.
            removeQueuedNode(rec);
            if (rec.generator !== null) {
                // Started generator suspended at a checkpoint: run the once-only
                // `return()` cleanup (finally blocks) as its own queue segment.
                enqueueCleanup(rec);
            } else {
                // The start segment never executed, so the generator was never
                // created and `run` was never invoked.
                rec.status = 'cancelled';
            }
            break;
        }

        case 'running-next':
            // The current next() cannot be interrupted; settleNext routes the
            // settled outcome into enqueueCleanup().
            break;

        case 'cleanup-queued':
        case 'running-return':
            // Cleanup is already underway / queued; nothing more to do.
            break;
        }
    }

    function removeQueuedNode(rec) {
        const node = rec.node;
        if (node) {
            q._tasks.remove(candidate => candidate === node);
            rec.node = null;
        }
    }

    function checkDone() {
        if (finished) {
            return;
        }
        for (const id of ids) {
            if (!isTerminal(records.get(id).status)) {
                return;
            }
        }
        // All task records are terminal; additionally require the shared
        // segment queue to be fully drained (cleanup callbacks included).
        if (q.running() !== 0 || q._tasks.length !== 0) {
            return;
        }
        finished = true;
        resolveDone(buildOutput());
    }

    function buildOutput() {
        const outResults = {};
        const outErrors = {};
        const outCancelled = [];
        for (const id of ids) {
            if (results.has(id)) {
                outResults[id] = results.get(id);
            }
            if (errors.has(id)) {
                outErrors[id] = errors.get(id);
            }
            if (cancelledSet.has(id)) {
                outCancelled.push(id);
            }
        }
        return { results: outResults, cancelled: outCancelled, errors: outErrors };
    }

    // Initial ready set: zero-dependency tasks enter the stable heap in
    // declaration order. All graph validation already succeeded above.
    for (const id of ids) {
        const rec = records.get(id);
        if (rec.deps.length === 0) {
            enqueueStart(rec);
        }
    }
    checkDone(); // resolves immediately for the empty graph

    return { done, setPriority, cancel };
}

// ----------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------

function isTerminal(status) {
    return status === 'succeeded' || status === 'failed' || status === 'cancelled';
}

function resolveConcurrency(concurrency, taskCount) {
    if (concurrency === undefined || concurrency === null) {
        return taskCount || 1;
    }
    if (typeof concurrency !== 'number' ||
        !Number.isFinite(concurrency) ||
        !Number.isInteger(concurrency) ||
        concurrency < 1) {
        throw new RangeError('priorityAuto: concurrency must be a positive integer');
    }
    return concurrency;
}

function validateGraph(tasks, concurrency) {
    if (tasks === null || typeof tasks !== 'object') {
        throw new TypeError('priorityAuto: tasks must be an object keyed by task id');
    }
    // Validate concurrency up front too, so no scheduler is created when the
    // call is invalid.
    resolveConcurrency(concurrency, Object.keys(tasks).length);

    const ids = Object.keys(tasks);
    const depsById = Object.create(null);
    const priorityById = Object.create(null);
    const runById = Object.create(null);
    const dependents = new Map();

    for (const id of ids) {
        const task = tasks[id];
        if (task === null || typeof task !== 'object') {
            throw new TypeError('priorityAuto task `' + id + '` must be an object with {deps, priority, run}');
        }
        if (!Array.isArray(task.deps) || task.deps.some(dep => typeof dep !== 'string')) {
            throw new TypeError('priorityAuto task `' + id + '` has an invalid deps array');
        }
        if (!Number.isFinite(task.priority)) {
            throw new RangeError('priorityAuto task `' + id + '` has an invalid priority (must be a finite number)');
        }
        if (typeof task.run !== 'function') {
            throw new TypeError('priorityAuto task `' + id + '` requires a run async generator function');
        }

        // Duplicate dependency entries describe the same edge; normalise so
        // readiness counting and cycle detection stay consistent.
        const deps = [...new Set(task.deps)];
        depsById[id] = deps;
        priorityById[id] = task.priority;
        runById[id] = task.run;

        for (const dep of deps) {
            if (!Object.prototype.hasOwnProperty.call(tasks, dep)) {
                throw new Error('priorityAuto task `' + id + '` has a non-existent dependency `' + dep + '`');
            }
            if (!dependents.has(dep)) {
                dependents.set(dep, new Set());
            }
            dependents.get(dep).add(id);
        }
    }

    // Kahn's algorithm for cycle detection, mirroring lib/auto.js.
    const indegree = new Map();
    for (const id of ids) {
        indegree.set(id, depsById[id].length);
    }
    const ready = ids.filter(id => indegree.get(id) === 0);
    let visited = 0;
    while (ready.length) {
        const current = ready.pop();
        visited += 1;
        for (const dependent of dependents.get(current) || []) {
            const nextIndegree = indegree.get(dependent) - 1;
            indegree.set(dependent, nextIndegree);
            if (nextIndegree === 0) {
                ready.push(dependent);
            }
        }
    }
    if (visited !== ids.length) {
        throw new Error('priorityAuto cannot execute tasks due to a recursive dependency');
    }

    return { ids, depsById, priorityById, runById, dependents };
}

function collectReachable(rootId, dependents) {
    const seen = new Set([rootId]);
    const stack = [rootId];
    while (stack.length) {
        const current = stack.pop();
        for (const dependent of dependents.get(current) || []) {
            if (!seen.has(dependent)) {
                seen.add(dependent);
                stack.push(dependent);
            }
        }
    }
    return seen;
}

function buildDependencyInput(rec, results) {
    const input = {};
    for (const dep of rec.deps) {
        input[dep] = results.get(dep);
    }
    return input;
}

// Rebuild a Heap after an in-place priority mutation, preserving every node's
// pushCount (stable equal-priority ordering by enqueue time).
function rebuildHeap(heap) {
    for (let i = (heap.heap.length >> 1) - 1; i >= 0; i -= 1) {
        heap.percDown(i);
    }
}
