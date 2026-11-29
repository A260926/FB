"use strict";
const assert = require('assert');
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');

// ---------------------------------------------------------------------------
// Helpers.  Every test fixture is a real module in a fresh temporary directory
// so the replay controller loads it through the real worker child process.
// ---------------------------------------------------------------------------

function tempTarget(source, name) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'jsfuzz-replay-'));
  const file = path.join(dir, name || 'target.js');
  fs.writeFileSync(file, source);
  return {dir, file};
}

function cleanup(dir) {
  try {
    fs.rmSync(dir, {recursive: true, force: true});
  } catch (e) {
    // best effort
  }
}

function digest(file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function sleep(ms) {
  return new Promise(resolve => setTimeout(resolve, ms));
}

async function activeWorkers() {
  // Child processes appear as ChildProcess handles on the parent.
  const handles = process._getActiveHandles();
  return handles.filter(h => h && h.constructor && h.constructor.name === 'ChildProcess');
}

function featureTuple(feature) {
  return JSON.parse(feature);
}

async function drain(controller) {
  const states = [];
  while (true) {
    const more = await controller.step();
    states.push(controller.state());
    if (!more) {
      return states;
    }
  }
}

// A target whose exported fuzz is synchronous and whose coverage depends on
// distinct commands.  It keeps pure in-memory state across calls.
const SYNC_TARGET = `
"use strict";
let phase = 0;
let hits = 0;
exports.fuzz = function fuzz(buf) {
  const command = buf.toString('utf8');
  if (command === 'alpha') { phase = 1; hits += 1; return; }
  if (command === 'beta') { if (phase === 1) { phase = 2; } return; }
  if (command === 'gamma') { if (phase === 2) { phase = 3; hits += 10; } return; }
  if (command === 'delta') { if (phase === 3) { hits += 100; } return; }
  if (command === 'epsilon') { if (phase >= 2) { hits += 1000; } return; }
  if (command.length === 0) { return; }
  hits += 1;
};
`;

const ASYNC_TARGET = `
"use strict";
let phase = 0;
exports.fuzz = async function fuzz(buf) {
  await Promise.resolve();
  const command = buf.toString('utf8');
  if (command === 'alpha') { phase = 1; return; }
  if (command === 'beta') { if (phase === 1) { phase = 2; } return; }
  if (command === 'gamma') { if (phase === 2) { phase = 3; } return; }
  if (command === 'delta') { if (phase === 3) { phase = 4; } return; }
  await Promise.resolve();
};
`;

// Two different coverage sets with the same *number* of features: one enters
// the 'left' branch, the other the 'right' branch.
const BRANCH_TARGET = `
"use strict";
exports.fuzz = function fuzz(buf) {
  const command = buf.toString('utf8');
  if (command === 'left') {
    const a = 1;
    return a + 1;
  }
  if (command === 'right') {
    let b = 2;
    b = b + 2;
    return b;
  }
  return 0;
};
`;

// ---------------------------------------------------------------------------
// stages: multi-stage plans with synchronous and asynchronous targets.
// ---------------------------------------------------------------------------
async function stages(c) {
  const {ReplayController} = c.production('replay');

  for (const [label, source] of [['sync', SYNC_TARGET], ['async', ASYNC_TARGET]]) {
    const fixture = tempTarget(source);
    try {
      const plan = [
        [Buffer.from('alpha'), Buffer.alloc(0)],
        [Buffer.from('beta'), Buffer.from('gamma')],
        [Buffer.from('delta'), Buffer.from('epsilon')],
      ];
      const controller = await ReplayController.create(fixture.file, plan, 'build-' + label);
      try {
        const initial = controller.state();
        c.check(initial.stage === 0, label + ': initial stage is 0');
        c.check(initial.cursor === 0, label + ': initial cursor is 0');
        c.check(initial.executions === 0, label + ': initial executions is 0');
        c.check(initial.corpusSize === 0, label + ': empty corpus starts empty');
        c.check(Array.isArray(initial.coverage) && initial.coverage.length === 0,
          label + ': empty corpus starts with empty coverage');

        let expectedStage = 0;
        let expectedCursor = 0;
        let steps = 0;
        for (let stage = 0; stage < plan.length; stage++) {
          for (let cursor = 0; cursor < plan[stage].length; cursor++) {
            const before = controller.state();
            c.check(before.stage === stage && before.cursor === cursor,
              label + ': cursor points at the next item');
            const progress = await controller.step();
            steps++;
            c.check(progress === true, label + ': step returns true while work remains');
            const after = controller.state();
            c.check(after.executions === steps, label + ': executions increments once per step');
            expectedCursor = cursor + 1;
            expectedStage = stage;
            if (expectedCursor >= plan[stage].length) {
              expectedStage = stage + 1;
              expectedCursor = 0;
            }
            c.check(after.stage === expectedStage && after.cursor === expectedCursor,
              label + ': cursor advances only after the item completes');
          }
        }
        const done = controller.state();
        c.check(done.stage === plan.length, label + ': completed stage equals number of stages');
        c.check(done.cursor === 0, label + ': completed cursor is 0');
        c.check(done.executions === 6, label + ': all six items executed');
        c.check(await controller.step() === false, label + ': step returns false when complete');
        c.check((await controller.step()) === false, label + ': still false after completion');

        // Coverage must be a real Istanbul feature set bound to the target.
        const targetDigest = digest(fixture.file);
        const tuples = done.coverage.map(featureTuple);
        c.check(done.coverage.length > 0, label + ': coverage is non-empty');
        c.check(tuples.every(t => Array.isArray(t) && t.length === 5),
          label + ': each feature is a 5-tuple');
        c.check(tuples.every(t => t[0] === 'target.js'), label + ': relative path is target file name');
        c.check(tuples.every(t => t[1] === targetDigest),
          label + ': source digest is the pre-instrumentation digest');
        c.check(tuples.every(t => ['s', 'f', 'b'].indexOf(t[2]) !== -1),
          label + ': feature kind is s, f or b');
        c.check(tuples.every(t => /^(0|[1-9][0-9]*)$/.test(t[3])),
          label + ': feature id is a decimal Istanbul key');
        c.check(tuples.every(t => (t[2] === 'b') || t[4] === 0),
          label + ': statement/function indices are 0');
        const keys = new Set(done.coverage);
        c.check(keys.size === done.coverage.length, label + ': coverage is de-duplicated');
        const sorted = done.coverage.slice().sort();
        c.check(JSON.stringify(sorted) === JSON.stringify(done.coverage),
          label + ': coverage is sorted');
        c.check(tuples.some(t => t[2] === 'b' && t[4] > 0),
          label + ': branch array indices are distinguished');
      } finally {
        await controller.close();
      }

      // Empty stages are skipped without consuming an item.
      const skipPlan = [[], [Buffer.from('alpha')], [], [Buffer.from('beta')]];
      const skip = await ReplayController.create(fixture.file, skipPlan, 'skip-' + label);
      try {
        c.check(skip.state().stage === 1 && skip.state().cursor === 0,
          label + ': empty stages are skipped when pointing at the next item');
        c.check(skip.state().executions === 0 && skip.state().corpusSize === 0,
          label + ': skipping empty stages does not execute anything');
        c.check(await skip.step() === true, label + ': empty leading stages still yield a step');
        const after = skip.state();
        c.check(after.executions === 1, label + ': empty stages do not count executions');
        c.check(after.stage === 3 && after.cursor === 0,
          label + ': empty stages are jumped over after one item');
        c.check(await skip.step() === true, label + ': last item executes');
        c.check(await skip.step() === false, label + ': empty trailing stage completes');
        c.check(skip.state().stage === 4 && skip.state().cursor === 0,
          label + ': completion stage counts empty stages');
      } finally {
        await skip.close();
      }

      // Only inputs that add new features are admitted, and duplicates are not.
      const admitPlan = [[Buffer.from('alpha'), Buffer.from('alpha'), Buffer.from('beta')]];
      const admit = await ReplayController.create(fixture.file, admitPlan, 'admit-' + label);
      try {
        await admit.step();
        c.check(admit.state().corpusSize === 1, label + ': first input with new features is admitted');
        await admit.step();
        c.check(admit.state().corpusSize === 1, label + ': identical input is not admitted twice');
        await admit.step();
        c.check(admit.state().corpusSize >= 1, label + ': corpus size is stable or grows');
        c.check(admit.state().executions === 3, label + ': duplicate inputs still count executions');
      } finally {
        await admit.close();
      }

      // Empty inputs are legal.
      const empty = await ReplayController.create(fixture.file, [[Buffer.alloc(0)]], 'empty-' + label);
      try {
        c.check(await empty.step() === true, label + ': empty input is executed');
        c.check(empty.state().executions === 1, label + ': empty input counts as an execution');
      } finally {
        await empty.close();
      }
    } finally {
      cleanup(fixture.dir);
    }
  }

  // buildID must be non-empty, for create and restore.
  const fixture = tempTarget(SYNC_TARGET);
  try {
    let rejected = false;
    try {
      await ReplayController.create(fixture.file, [[Buffer.from('alpha')]], '');
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'empty buildID is rejected by create');

    const ok = await ReplayController.create(fixture.file, [[Buffer.from('alpha')]], 'b');
    const blob = await ok.checkpoint();
    await ok.close();
    rejected = false;
    try {
      await ReplayController.restore(fixture.file, blob, '');
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'empty buildID is rejected by restore');
    c.check(Buffer.isBuffer(blob) && blob.length > 0, 'checkpoint returns a non-empty Buffer');
  } finally {
    cleanup(fixture.dir);
  }
}

// ---------------------------------------------------------------------------
// priming: checkpoint/restore rebuilds memory and the suffix matches.
// ---------------------------------------------------------------------------
async function priming(c) {
  const {ReplayController} = c.production('replay');

  const fixture = tempTarget(SYNC_TARGET);
  try {
    const plan = [
      [Buffer.from('alpha'), Buffer.from('beta')],
      [Buffer.from('gamma'), Buffer.from('epsilon')],
      [Buffer.from('delta')],
    ];

    // Reference: one uninterrupted session.
    const reference = await ReplayController.create(fixture.file, plan, 'prime');
    const referenceStates = await drain(reference);
    const finalReference = reference.state();
    await reference.close();

    const blob = await (async () => {
      const live = await ReplayController.create(fixture.file, plan, 'prime');
      try {
        await live.step();
        await live.step();
        const snapshot = await live.checkpoint();
        const snapshotState = live.state();
        const restored = await ReplayController.restore(fixture.file, snapshot, 'prime');
        try {
          c.check(JSON.stringify(restored.state()) === JSON.stringify(snapshotState),
            'restored state matches the checkpoint position');
          c.check(restored.state().executions === 2, 'restored executions reflect the committed prefix');
          const suffix = [];
          while (true) {
            const more = await restored.step();
            suffix.push(restored.state());
            if (!more) {
              break;
            }
          }
          const referenceSuffix = referenceStates.slice(2);
          c.check(JSON.stringify(suffix) === JSON.stringify(referenceSuffix),
            'suffix after restore matches the uninterrupted session item for item');
          c.check(JSON.stringify(restored.state()) === JSON.stringify(finalReference),
            'final state after restore matches uninterrupted session');
        } finally {
          await restored.close();
        }
        return snapshot;
      } finally {
        await live.close();
      }
    })();

    // Checkpoint bytes are stable for identical logical state.
    const a = await ReplayController.create(fixture.file, plan, 'prime');
    await a.step();
    await a.step();
    const first = await a.checkpoint();
    const second = await a.checkpoint();
    await a.close();
    c.check(first.equals(second), 'checkpoint bytes are stable for unchanged state');
    c.check(first.equals(blob), 'checkpoint bytes are reproducible across processes');
    const text = first.toString('utf8');
    c.check(text.indexOf(fixture.dir) === -1, 'checkpoint contains no absolute paths');
    const parsed = JSON.parse(text);
    c.check(parsed && parsed.payload && parsed.sha256, 'checkpoint carries payload and digest');
    c.check(parsed.payload.buildID === 'prime', 'checkpoint stores the buildID');
    c.check(Array.isArray(parsed.payload.plan) && parsed.payload.plan.length === plan.length,
      'checkpoint stores the complete plan');
    c.check(parsed.payload.corpus.every(x => typeof x === 'string'),
      'checkpoint stores corpus as self-contained bytes');
    const checkpointCorpus = parsed.payload.corpus.map(
      x => Buffer.from(x, 'base64').toString('utf8'));
    c.check(checkpointCorpus.indexOf('alpha') !== -1,
      'checkpoint corpus holds the admitted input bytes');
    c.check(parsed.payload.feedback.length === 2, 'checkpoint stores per-item feedback');

    // The archive is self-contained: restore works after the fixtures move.
    const movedDir = fs.mkdtempSync(path.join(os.tmpdir(), 'jsfuzz-replay-moved-'));
    const movedFile = path.join(movedDir, 'target.js');
    fs.copyFileSync(fixture.file, movedFile);
    try {
      const restored = await ReplayController.restore(movedFile, first, 'prime');
      try {
        c.check(restored.state().executions === 2, 'archive restores in a different directory');
      } finally {
        await restored.close();
      }
    } finally {
      cleanup(movedDir);
    }

    // Different buildID is rejected before any worker starts.
    let rejected = false;
    try {
      await ReplayController.restore(fixture.file, first, 'other-build');
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'restore rejects a different buildID');

    // Corrupt, truncated and trailing data are rejected.
    for (const [label, corrupt] of [
      ['truncated', first.slice(0, first.length - 10)],
      ['trailing', Buffer.concat([first, Buffer.from('!')])],
      ['garbage', Buffer.from('not json at all')],
      ['flipped', (() => {
        const copy = Buffer.from(first);
        copy[copy.length - 20] ^= 0x01;
        return copy;
      })()],
    ]) {
      rejected = false;
      try {
        await ReplayController.restore(fixture.file, corrupt, 'prime');
      } catch (e) {
        rejected = true;
      }
      c.check(rejected, 'restore rejects ' + label + ' checkpoint bytes');
    }

    // A target change is rejected even when the total feature count is the same.
    const tamperedDir = tempTarget(SYNC_TARGET);
    const tamperedPlan = [[Buffer.from('alpha')], [Buffer.from('beta')]];
    const tampered = await ReplayController.create(tamperedDir.file, tamperedPlan, 'prime');
    await tampered.step();
    const tamperedBlob = await tampered.checkpoint();
    await tampered.close();
    fs.writeFileSync(tamperedDir.file, SYNC_TARGET.replace('hits += 1;', 'hits += 2;'));
    rejected = false;
    try {
      await ReplayController.restore(tamperedDir.file, tamperedBlob, 'prime');
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'restore rejects a changed target');
    cleanup(tamperedDir.dir);

    // A target change is caught even at execution 0, before any replay.
    const freshFixture = tempTarget(SYNC_TARGET);
    const fresh = await ReplayController.create(freshFixture.file,
      [[Buffer.from('alpha')]], 'prime');
    const freshBlob = await fresh.checkpoint();
    await fresh.close();
    fs.writeFileSync(freshFixture.file, SYNC_TARGET.replace('hits += 1;', 'hits += 9;'));
    rejected = false;
    try {
      await ReplayController.restore(freshFixture.file, freshBlob, 'prime');
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'restore rejects a changed target even with zero executions');
    cleanup(freshFixture.dir);

    // Mutating the input plan buffers must not affect the session.
    const isolateFixture = tempTarget(SYNC_TARGET);
    try {
      const planBuffers = [[Buffer.from('alpha'), Buffer.from('beta')]];
      const isolated = await ReplayController.create(isolateFixture.file, planBuffers, 'iso');
      planBuffers[0][0].write('zzzzz');
      planBuffers.push([Buffer.from('gamma')]);
      try {
        const firstState = isolated.state();
        c.check(firstState.executions === 0 && firstState.stage === 0 && firstState.cursor === 0,
          'mutating the create plan does not disturb a fresh session');
        await isolated.step();
        await isolated.step();
        c.check(isolated.state().executions === 2, 'create kept its own copy of the plan');
        c.check(await isolated.step() === false, 'mutated plan did not add stages');
        // Mutating a returned state must not affect the controller.
        const snapshot = isolated.state();
        snapshot.coverage.push('["bogus","0000000000000000000000000000000000000000000000000000000000000000","s","0",0]');
        snapshot.executions = 999;
        c.check(isolated.state().executions === 2, 'state returns an isolated object');
        c.check(isolated.state().coverage.indexOf('["bogus","0000000000000000000000000000000000000000000000000000000000000000","s","0",0]') === -1,
          'state coverage array is not shared with the session');
      } finally {
        await isolated.close();
      }

      // Mutating a returned checkpoint Buffer must not corrupt later checkpoints.
      const bufferSession = await ReplayController.create(isolateFixture.file,
        [[Buffer.from('alpha')], [Buffer.from('beta')]], 'iso');
      try {
        await bufferSession.step();
        const first = await bufferSession.checkpoint();
        const pristine = Buffer.from(first);
        first.fill(0);
        const second = await bufferSession.checkpoint();
        c.check(second.equals(pristine), 'mutating a checkpoint Buffer does not affect the session');
        // And the session still runs from its real state.
        c.check(await bufferSession.step() === true, 'session continues after buffer mutation');
        c.check(bufferSession.state().executions === 2, 'buffer mutation did not change executions');
      } finally {
        await bufferSession.close();
      }
    } finally {
      cleanup(isolateFixture.dir);
    }

    // Same number of features, different features: must be distinguishable.
    const branch = tempTarget(BRANCH_TARGET);
    try {
      const left = await ReplayController.create(branch.file, [[Buffer.from('left')]], 'branch');
      await left.step();
      const leftBlob = await left.checkpoint();
      const leftCoverage = left.state().coverage.slice();
      await left.close();

      const right = await ReplayController.create(branch.file, [[Buffer.from('right')]], 'branch');
      await right.step();
      const rightCoverage = right.state().coverage.slice();
      await right.close();

      c.check(leftCoverage.length > 0 && rightCoverage.length > 0,
        'branch fixtures both produce coverage');
      c.check(JSON.stringify(leftCoverage) !== JSON.stringify(rightCoverage),
        'same-size coverage sets with different features are distinguished');
      // Restoring the left checkpoint with a right-branch replay must fail.
      // We simulate by editing the recorded feature set to the right set while
      // keeping the digest valid.
      const parsed = JSON.parse(leftBlob.toString('utf8'));
      parsed.payload.feedback[0].features = rightCoverage;
      parsed.sha256 = crypto.createHash('sha256')
        .update(JSON.stringify(parsed.payload)).digest('hex');
      const forged = Buffer.from(JSON.stringify(parsed), 'utf8');
      let rejected = false;
      try {
        await ReplayController.restore(branch.file, forged, 'branch');
      } catch (e) {
        rejected = true;
      }
      c.check(rejected, 'restore rejects feedback whose feature set differs from replay');
    } finally {
      cleanup(branch.dir);
    }

    // Malformed plan/cursor/statistics are rejected.
    const base = await ReplayController.create(fixture.file, plan, 'prime');
    await base.step();
    const baseBlob = await base.checkpoint();
    await base.close();
    const mutations = [
      ['cursor', p => { p.payload.cursor = 99; }],
      ['executions', p => { p.payload.executions = 99; p.payload.feedback = []; }],
      ['stage', p => { p.payload.stage = 99; }],
      ['plan', p => { p.payload.plan = 'nope'; }],
      ['feedback order', p => { p.payload.feedback[0].cursor = 99; }],
      ['non-cumulative', p => { p.payload.feedback[0].features = []; }],
    ];
    for (const [label, mutate] of mutations) {
      const copy = JSON.parse(baseBlob.toString('utf8'));
      mutate(copy);
      copy.sha256 = crypto.createHash('sha256')
        .update(JSON.stringify(copy.payload)).digest('hex');
      let rejected = false;
      try {
        await ReplayController.restore(fixture.file, Buffer.from(JSON.stringify(copy), 'utf8'), 'prime');
      } catch (e) {
        rejected = true;
      }
      c.check(rejected, 'restore rejects inconsistent ' + label);
    }
  } finally {
    cleanup(fixture.dir);
  }
}

// ---------------------------------------------------------------------------
// protocol: busy rejection, worker generations and stray messages.
// ---------------------------------------------------------------------------
async function protocol(c) {
  const {ReplayController} = c.production('replay');
  const protocolModule = c.production('protocol');

  const fixture = tempTarget(ASYNC_TARGET);
  try {
    // Busy sessions explicitly reject step and checkpoint rather than
    // interleaving two requests.
    const busy = await ReplayController.create(fixture.file,
      [[Buffer.from('alpha'), Buffer.from('beta')]], 'protocol');
    try {
      const first = busy.step();
      let stepBusy = false;
      try {
        await busy.step();
      } catch (e) {
        stepBusy = /busy/i.test(String(e && e.message));
      }
      c.check(stepBusy, 'step while busy is rejected');
      let checkpointBusy = false;
      try {
        await busy.checkpoint();
      } catch (e) {
        checkpointBusy = /busy/i.test(String(e && e.message));
      }
      c.check(checkpointBusy, 'checkpoint while busy is rejected');
      c.check(await first === true, 'the outstanding step still completes');
      c.check(busy.state().executions === 1, 'busy rejection does not advance the cursor');
      c.check(await busy.checkpoint() instanceof Buffer, 'checkpoint succeeds once idle');
    } finally {
      await busy.close();
    }

    // Closed sessions refuse further work and do not leave a worker behind.
    const closed = await ReplayController.create(fixture.file,
      [[Buffer.from('alpha')]], 'protocol');
    await closed.close();
    let rejected = false;
    try {
      await closed.step();
    } catch (e) {
      rejected = true;
    }
    c.check(rejected, 'step after close is rejected');
    c.check(await closed.close() === undefined, 'close is idempotent');

    // Real worker processes are used: a live session holds a child process.
    const live = await ReplayController.create(fixture.file,
      [[Buffer.from('alpha')]], 'protocol');
    try {
      const during = await activeWorkers();
      c.check(during.length >= 1, 'a live replay session owns a real worker process');
    } finally {
      await live.close();
    }
    let remaining = await activeWorkers();
    for (let i = 0; i < 50 && remaining.length > 0; i++) {
      await sleep(20);
      remaining = await activeWorkers();
    }
    c.check(remaining.length === 0, 'close reclaims the worker process');

    // The worker ignores stale session, generation and sequence messages.
    const workerModule = path.join(process.env.TASK_BUILD, 'src', 'worker.js');
    const childProcess = require('child_process');
    const targetDigest = digest(fixture.file);
    const config = Buffer.from(JSON.stringify({
      sessionId: 'session-A',
      generation: 7,
      rootDir: fs.realpathSync(fixture.dir),
      target: fs.realpathSync(fixture.file),
    }), 'utf8').toString('base64');
    const child = childProcess.fork(workerModule, ['--replay-config', config], {
      stdio: ['ignore', 'ignore', 'ignore', 'ipc'],
    });
    try {
      const ready = await new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error('worker never became ready')), 10000);
        child.once('message', m => {
          if (m && m.type === protocolModule.WorkerMessageType.REPLAY_READY) {
            clearTimeout(timer);
            resolve(m);
          }
        });
        child.once('exit', (code, signal) => {
          clearTimeout(timer);
          reject(new Error('worker exited before ready ' + code + ' ' + signal));
        });
      });
      c.check(ready.sessionId === 'session-A' && ready.generation === 7,
        'worker reports its session and generation');

      function send(msg) {
        return new Promise((resolve, reject) => {
          child.send(msg, err => err ? reject(err) : resolve());
        });
      }
      function nextMessage(ms) {
        return new Promise(resolve => {
          const timer = setTimeout(() => {
            child.off('message', onMessage);
            resolve(null);
          }, ms);
          const onMessage = m => {
            if (m && m.type === protocolModule.WorkerMessageType.REPLAY_RESULT) {
              clearTimeout(timer);
              child.off('message', onMessage);
              resolve(m);
            }
          };
          child.on('message', onMessage);
        });
      }

      const work = (sessionId, generation, seq, text) => ({
        type: protocolModule.ManageMessageType.REPLAY_WORK,
        sessionId,
        generation,
        seq,
        buf: Buffer.from(text),
      });

      // Wrong session and wrong generation are ignored.
      await send(work('session-B', 7, 0, 'alpha'));
      await send(work('session-A', 8, 0, 'alpha'));
      c.check(await nextMessage(300) === null, 'stale session and generation are ignored');

      // A valid request produces exactly one result for its sequence.
      await send(work('session-A', 7, 0, 'alpha'));
      const first = await nextMessage(5000);
      c.check(first !== null, 'a valid sequence produces a result');
      c.check(first.seq === 0, 'the result echoes the request sequence');
      c.check(Array.isArray(first.features) && first.features.length > 0,
        'the result carries a real feature set');
      c.check(first.features.every(f => {
        const t = JSON.parse(f);
        return t[0] === 'target.js' && t[1] === targetDigest;
      }), 'worker features are bound to the target file and digest');
      c.check(first.modules['target.js'] === targetDigest,
        'worker reports the module digest map');

      // Duplicate and out-of-order sequences do not execute again.
      await send(work('session-A', 7, 0, 'beta'));
      c.check(await nextMessage(300) === null, 'duplicate sequence is ignored');
      await send(work('session-A', 7, 3, 'beta'));
      const advanced = await nextMessage(5000);
      c.check(advanced !== null && advanced.seq === 3, 'a newer sequence executes');
      await send(work('session-A', 7, 1, 'gamma'));
      c.check(await nextMessage(300) === null, 'late out-of-order sequence is ignored');
      c.check(child.exitCode === null, 'worker survives stray messages');
    } finally {
      await new Promise(resolve => {
        if (child.exitCode !== null || child.signalCode !== null) {
          resolve();
          return;
        }
        child.once('exit', resolve);
        child.kill('SIGKILL');
      });
    }

    // A checkpoint must not inject recorded coverage: restoring recomputes it.
    const source = tempTarget(SYNC_TARGET);
    try {
      const record = await ReplayController.create(source.file,
        [[Buffer.from('alpha')], [Buffer.from('beta')]], 'protocol');
      await record.step();
      const blob = await record.checkpoint();
      await record.close();
      const parsed = JSON.parse(blob.toString('utf8'));
      // Remove recorded coverage entirely; restore must rebuild it by replay
      // rather than trusting the archive.
      parsed.payload.feedback[0].features = [];
      parsed.sha256 = crypto.createHash('sha256')
        .update(JSON.stringify(parsed.payload)).digest('hex');
      let rejected = false;
      try {
        await ReplayController.restore(source.file,
          Buffer.from(JSON.stringify(parsed), 'utf8'), 'protocol');
      } catch (e) {
        rejected = true;
      }
      c.check(rejected, 'restore re-executes the prefix instead of trusting stored coverage');
      remaining = await activeWorkers();
      for (let i = 0; i < 50 && remaining.length > 0; i++) {
        await sleep(20);
        remaining = await activeWorkers();
      }
      c.check(remaining.length === 0, 'failed restore reclaims its worker');
    } finally {
      cleanup(source.dir);
    }

    // Target exceptions terminate the session and reject further steps.
    const boom = tempTarget(`
"use strict";
let calls = 0;
exports.fuzz = async function fuzz(buf) {
  calls += 1;
  if (buf.toString('utf8') === 'boom') { throw new Error('target exploded'); }
  return calls;
};
`);
    try {
      const failing = await ReplayController.create(boom.file,
        [[Buffer.from('fine')], [Buffer.from('boom'), Buffer.from('after')]], 'protocol');
      try {
        c.check(await failing.step() === true, 'a successful step precedes the failure');
        let failed = false;
        try {
          await failing.step();
        } catch (e) {
          failed = true;
        }
        c.check(failed, 'a target exception surfaces from step');
        let subsequent = false;
        try {
          await failing.step();
        } catch (e) {
          subsequent = true;
        }
        c.check(subsequent, 'later steps are rejected after termination');
        c.check(failing.state().executions === 1, 'a failed execution is not counted');
      } finally {
        await failing.close();
      }
      remaining = await activeWorkers();
      for (let i = 0; i < 50 && remaining.length > 0; i++) {
        await sleep(20);
        remaining = await activeWorkers();
      }
      c.check(remaining.length === 0, 'a terminated session leaves no worker process');
    } finally {
      cleanup(boom.dir);
    }

    // An escaping instrumented module is rejected.
    const escapeDir = fs.mkdtempSync(path.join(os.tmpdir(), 'jsfuzz-replay-escape-'));
    const outsideDir = fs.mkdtempSync(path.join(os.tmpdir(), 'jsfuzz-replay-outside-'));
    try {
      const outside = path.join(outsideDir, 'helper.js');
      fs.writeFileSync(outside, 'exports.value = 1;\n');
      const entry = path.join(escapeDir, 'target.js');
      fs.writeFileSync(entry,
        `"use strict";\nconst helper = require(${JSON.stringify(outside)});\nexports.fuzz = function fuzz() { return helper.value; };\n`);
      let rejected = false;
      try {
        const escaping = await ReplayController.create(entry, [[Buffer.from('x')]], 'escape');
        await escaping.step();
      } catch (e) {
        rejected = true;
      }
      c.check(rejected, 'instrumented module escaping the target directory is rejected');
      remaining = await activeWorkers();
      for (let i = 0; i < 50 && remaining.length > 0; i++) {
        await sleep(20);
        remaining = await activeWorkers();
      }
      c.check(remaining.length === 0, 'escaping-module failure reclaims its worker');

      // Node builtins are excluded from the coverage set.
      const builtinEntry = path.join(escapeDir, 'builtin.js');
      fs.writeFileSync(builtinEntry,
        `"use strict";\nconst path = require('path');\nexports.fuzz = function fuzz(buf) { return path.basename(buf.toString('utf8')); };\n`);
      const builtin = await ReplayController.create(builtinEntry, [[Buffer.from('a/b')]], 'escape');
      try {
        await builtin.step();
        const coverage = builtin.state().coverage.map(featureTuple);
        c.check(coverage.length > 0, 'builtin target still reports its own coverage');
        c.check(coverage.every(t => t[0] === 'builtin.js'),
          'Node builtin modules are excluded from the feature set');
      } finally {
        await builtin.close();
      }
    } finally {
      cleanup(escapeDir);
      cleanup(outsideDir);
    }
  } finally {
    cleanup(fixture.dir);
  }
}

module.exports = {stages, priming, protocol};
