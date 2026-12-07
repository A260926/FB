// Usage example for ../lib/priorityAuto.js
//
// An offline editor runs a small graph of preview tasks. Each task is an
// async generator: every `yield` is a pausable checkpoint, and only the final
// `return` value becomes the task result and unlocks its dependents.
//
// Run it with:  node examples/priority-auto.example.mjs
import priorityAuto from '../lib/priorityAuto.js';

const tick = () => new Promise(resolve => setImmediate(resolve));

const deferred = () => {
    let resolve;
    const promise = new Promise(r => { resolve = r; });
    return { promise, resolve };
};

async function waitFor(predicate) {
    const deadline = Date.now() + 5000;
    while (!predicate()) {
        if (Date.now() > deadline) throw new Error('example timed out');
        await tick();
    }
}

const log = [];
const note = message => log.push(message);

// Controlled gates stand in for user events / I/O checkpoints so the demo
// interleaving is deterministic. Real code would await its own promises.
const assetGate = deferred();        // holds loadAssets' first next()
const lintGate = deferred();         // holds spellCheck's checkpoint segment
const staleHold = deferred();        // holds stalePreview's first next()
const staleFinallyGate = deferred(); // holds stalePreview's finally cleanup

const preview = priorityAuto({
    // Shared predecessor: loads the assets every preview needs.
    loadAssets: {
        deps: [],
        priority: 5, // smaller number = higher priority
        async *run() {
            note('loadAssets: start');
            await assetGate.promise; // the first next() stays in flight here
            note('loadAssets: reached checkpoint');
            yield 'assets-loaded'; // checkpoint: scheduler may switch tasks here
            return { assets: ['font.woff2', 'theme.css'] }; // published result
        }
    },

    // Main render waits for the asset results.
    renderPreview: {
        deps: ['loadAssets'],
        priority: 4,
        async *run(results) {
            note('renderPreview: start, assets = ' + JSON.stringify(results.loadAssets.assets));
            yield 'rendered-frame';
            note('renderPreview: checkpoint resumed');
            return 'preview-ready';
        }
    },

    // Spell check starts low priority; focusing that panel raises it.
    spellCheck: {
        deps: [],
        priority: 9,
        async *run() {
            note('spellCheck: start (priority 9)');
            await lintGate.promise;
            yield 'spell-check-checkpoint';
            note('spellCheck: resumed after checkpoint');
            return 'no spelling errors';
        }
    },

    // A stale preview branch the user cancels after it reaches a checkpoint.
    // Its transitive successor is cancelled together with it; its finally
    // block runs once via the scheduler's return() cleanup segment.
    stalePreview: {
        deps: ['loadAssets'],
        priority: 2,
        async *run() {
            note('stalePreview: start');
            try {
                await staleHold.promise;
                note('stalePreview: reached checkpoint');
                yield 'stale-checkpoint';
                note('stalePreview: resumed (should not happen after cancel)');
                return 'stale-done';
            } finally {
                note('stalePreview: finally cleanup began');
                await staleFinallyGate.promise; // release resources
                note('stalePreview: finally cleanup finished');
            }
        }
    },
    staleReport: {
        deps: ['stalePreview'],
        priority: 2,
        async *run() {
            note('staleReport: this must never run');
            return 'stale-report';
        }
    }
}, 1); // one concurrent iterator operation / cleanup at a time

// --- Script the editor interactions ---------------------------------------

await waitFor(() => log.includes('loadAssets: start'));

// The user switches focus to the spell-check panel: raise its priority while
// it is still queued. The new order takes effect at the next checkpoint.
note('setPriority(spellCheck, 0) -> ' + preview.setPriority('spellCheck', 0));

// Asset loading reaches its checkpoint; with concurrency 1 the reprioritized
// spell check is dispatched before loadAssets' continuation.
assetGate.resolve();
await waitFor(() => log.includes('spellCheck: start (priority 9)'));

// Let spell check finish, then loadAssets completes and unlocks the branches.
lintGate.resolve();
await waitFor(() => log.includes('stalePreview: start'));

// The user cancels the stale preview branch (and its staleReport successor)
// while its current next() is still in flight.
note('cancel(stalePreview) -> ' + preview.cancel('stalePreview'));
note('cancel(stalePreview again) -> ' + preview.cancel('stalePreview'));

// Let the in-flight next settle at the checkpoint; the scheduler then runs
// return() once and waits for the finally cleanup gate.
staleHold.resolve();
await waitFor(() => log.includes('stalePreview: finally cleanup began'));
staleFinallyGate.resolve();

const { results, cancelled, errors } = await preview.done;

console.log(log.join('\n'));
console.log('\nresults  = ' + JSON.stringify(results, null, 2));
console.log('cancelled= ' + JSON.stringify(cancelled));
console.log('errors   = ' + JSON.stringify(errors));
