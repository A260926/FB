// Target checks for the parallel({ name: machine }, ...transitions) descriptor.
//
// The three groups map to the required scenarios:
//   branch_join   - synchronous-final + asynchronous branches, exact done payload/count
//   local_retry   - one branch succeeds, the other fails and is retried in place
//   parent_reentry- leave/re-enter the parent from inside onChange, stale groups isolated
//
// Ordering is driven by explicit deferred resolutions and event sends; the only
// waiting is draining microtasks/setImmediate so Promise reactions run. No wall
// clock timing decides ordering, and every scenario drives the real interpreter
// through the parallel descriptor (never multiple standalone interprets).

import * as robot from '../machine.js';

const {
  createMachine,
  state,
  transition,
  reduce,
  action,
  invoke,
  interpret,
  parallel
} = robot;

const flush = async (rounds = 20) => {
  for(let i = 0; i < rounds; i++)
    await new Promise(resolve => setImmediate(resolve));
};

const deferred = () => {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

const branchStates = service => {
  if(!service || !service.children) return null;
  return Object.fromEntries(
    Object.entries(service.children).map(([name, child]) => [name, child.machine.current])
  );
};

export default {
  // Mixed synchronous-final and asynchronous completion. Verifies the joined
  // done event data (one context per branch), that done fires exactly once,
  // that child changes reach the parent onChange, and that debug validates
  // transition targets hidden inside parallel branches.
  async branch_join(c) {
    // A child machine with a bad target created BEFORE debug is loaded:
    // debug's _create does not exist yet, so construction succeeds.
    const hiddenBad = createMachine({
      hidden: state(transition('go', 'secret-missing'))
    });
    c.ok(hiddenBad, 'pre-debug child machine created');

    // Branch table invariants are enforced eagerly by parallel().
    c.throws(() => parallel({}), TypeError, 'empty branch table throws TypeError');
    c.throws(() => parallel({ preview: {} }), TypeError, 'non-machine branch throws TypeError');
    c.throws(() => parallel(null), TypeError, 'null branch table throws TypeError');

    // Loading debug now installs validation; creating a parallel parent must
    // traverse the named branches and report the bad target inside the child.
    await import('../debug.js');
    c.throws(
      () => createMachine({ boot: parallel({ hiddenBad }) }),
      /unknown state: secret-missing/,
      'debug checks transition targets inside parallel branches'
    );

    // --- Scenario machines -------------------------------------------------
    let previewEntries = 0;
    const preview = createMachine(
      {
        // Plain final initial state: synchronous success at group start.
        ready: state(action(() => { previewEntries++; }))
      },
      (ctx = {}) => ({ ...ctx, branch: 'preview', pixels: 12 })
    );

    const capabilitiesWork = deferred();
    let capabilitiesInvokeEntries = 0;
    const capabilities = createMachine(
      {
        checking: invoke(
          () => {
            capabilitiesInvokeEntries++;
            return capabilitiesWork.promise;
          },
          transition('done', 'ready', reduce((ctx, event) => ({ ...ctx, hardware: event.data }))),
          transition('error', 'failed')
        ),
        ready: state(),
        failed: state()
      },
      (ctx = {}) => ({ ...ctx, branch: 'capabilities' })
    );

    let joinReducerCalls = 0;
    const parent = createMachine(
      {
        boot: parallel(
          { preview, capabilities },
          transition('done', 'joined', reduce((ctx, event) => {
            joinReducerCalls++;
            return { ...ctx, join: event.data, joinCount: joinReducerCalls };
          }))
        ),
        joined: state()
      },
      (ctx = {}) => ({ ...ctx, app: 'panel' })
    );

    const notes = [];
    const service = interpret(parent, observer => {
      notes.push({
        parent: observer.machine.current,
        branches: branchStates(observer)
      });
    });

    // --- Startup state: preview already final, capabilities still running ---
    c.equal(service.machine.current, 'boot', 'parent waits in parallel state');
    c.ok(service.children, 'service.children is exposed');
    c.deepEqual(
      Object.keys(service.children).sort(),
      ['capabilities', 'preview'],
      'children keyed by branch names'
    );
    const previewChild = service.children.preview;
    const capabilitiesChild = service.children.capabilities;
    c.equal(previewChild.machine.current, 'ready', 'sync branch reached final state');
    c.ok(previewChild.machine.state.value.final, 'preview is final');
    c.equal(capabilitiesChild.machine.current, 'checking', 'async branch still running');
    c.equal(previewEntries, 1, 'preview entry action ran once at start');
    c.equal(capabilitiesInvokeEntries, 1, 'capabilities invoke started once');
    c.equal(joinReducerCalls, 0, 'no early join from the synchronous branch');
    c.equal(service.context.join, undefined, 'parent context untouched before join');

    // Unknown branch references are TypeErrors for both control messages.
    c.throws(
      () => service.send({ type: 'parallel.send', branch: 'ghost', event: { type: 'x' } }),
      TypeError,
      'parallel.send unknown branch throws TypeError'
    );
    c.throws(
      () => service.send({ type: 'parallel.retry', branch: 'ghost' }),
      TypeError,
      'parallel.retry unknown branch throws TypeError'
    );

    // --- Complete the asynchronous branch (deterministic, no timers) --------
    capabilitiesWork.resolve({ sensors: 3 });
    await flush();

    c.equal(service.machine.current, 'joined', 'parent followed done transition');
    c.equal(joinReducerCalls, 1, 'done guard/reduce ran exactly once');
    c.equal(service.context.joinCount, 1, 'join counted once in context');

    // The done payload maps every branch name to that branch's context.
    c.deepEqual(
      service.context.join.preview,
      { app: 'panel', branch: 'preview', pixels: 12 },
      'done data.preview is the preview context'
    );
    c.deepEqual(
      service.context.join.capabilities,
      { app: 'panel', branch: 'capabilities', hardware: { sensors: 3 } },
      'done data.capabilities is the capabilities context after its reducer'
    );
    c.ok(
      service.context.join.preview === previewChild.context,
      'done data uses the live preview branch context'
    );
    c.ok(
      service.context.join.capabilities === capabilitiesChild.context,
      'done data uses the live capabilities branch context'
    );

    // Leaving the parallel state clears the named children.
    c.equal(service.children, undefined, 'children cleared after parent leaves parallel');

    // Parent onChange was invoked for branch progress and for the join.
    c.ok(
      notes.some(note => note.parent === 'boot' &&
        note.branches && note.branches.preview === 'ready' &&
        note.branches.capabilities === 'ready'),
      'branch completion forwarded through parent onChange with branch states'
    );
    c.ok(
      notes.some(note => note.parent === 'joined' && note.branches === null),
      'final parent transition notified onChange after children were cleared'
    );
    c.equal(
      notes.filter(note => note.parent === 'joined').length,
      1,
      'exactly one join transition notification'
    );

    // The successful sync branch's entry action count stays at one and the
    // joined context still references its original context object.
    c.equal(previewEntries, 1, 'synchronous branch entry action ran exactly once');
    c.equal(previewChild.machine.current, 'ready', 'sync branch remains its final service');
  },

  // One branch succeeds immediately, the other fails into final `failed`, is
  // retried once from its original machine with the failed context as
  // initialContext and the retry envelope as entry event. Sibling service
  // identity/context and its entry count must survive untouched.
  async local_retry(c) {
    let previewEntries = 0;
    const preview = createMachine(
      {
        ready: state(action(() => { previewEntries++; }))
      },
      (ctx = {}) => ({ ...ctx, who: 'preview' })
    );

    let checkingEntries = 0;
    let failedEntries = 0;
    const capabilities = createMachine(
      {
        checking: state(
          action(() => { checkingEntries++; }),
          transition('fail', 'failed', reduce((ctx, event) => ({ ...ctx, lastError: event.reason }))),
          transition('pass', 'ready', reduce((ctx, event) => ({ ...ctx, result: event.result })))
        ),
        failed: state(action(() => { failedEntries++; })),
        ready: state()
      },
      (ctx = {}, entryEvent) => ({
        ...ctx,
        attempt: (ctx.attempt || 0) + 1,
        entryType: entryEvent ? entryEvent.type : undefined
      })
    );

    let doneCalls = 0;
    const parent = createMachine(
      {
        boot: parallel(
          { preview, capabilities },
          transition('done', 'ready', reduce((ctx, event) => {
            doneCalls++;
            return { ...ctx, outcome: event.data, doneCount: doneCalls };
          }))
        ),
        ready: state()
      },
      (ctx = {}) => ({ ...ctx, run: 1 })
    );

    const calls = [];
    const service = interpret(parent, observer => {
      calls.push({
        parent: observer.machine.current,
        preview: branchStates(observer) ? branchStates(observer).preview : null,
        capabilities: branchStates(observer) ? branchStates(observer).capabilities : null
      });
    });

    const previewService = service.children.preview;
    const previewContext = previewService.context;
    c.equal(previewService.machine.current, 'ready', 'preview succeeds synchronously first');
    c.equal(previewEntries, 1, 'preview entry action count is one');
    c.equal(checkingEntries, 1, 'capabilities initial checking entry ran once');
    c.equal(calls.length, 0, 'plain initial states do not emit onChange at interpret');

    // Fail the capabilities branch only.
    service.send({ type: 'parallel.send', branch: 'capabilities', event: { type: 'fail', reason: 'denied' } });
    const failedService = service.children.capabilities;
    c.equal(failedService.machine.current, 'failed', 'capabilities reached final failed');
    c.ok(failedService.machine.state.value.final, 'failed state is final');
    c.equal(failedService.context.lastError, 'denied', 'failure reducer recorded reason');
    c.equal(failedService.context.attempt, 1, 'first attempt context');
    c.equal(failedEntries, 1, 'failed entry action ran once');
    c.equal(service.machine.current, 'boot', 'parent stays in parallel after branch failure');
    c.equal(doneCalls, 0, 'no done on branch failure');

    // The successful sibling is the same service instance and context.
    c.equal(service.children.preview, previewService, 'successful sibling keeps same service');
    c.ok(service.children.preview.context === previewContext, 'successful sibling keeps same context');
    c.equal(previewEntries, 1, 'sibling entry action not re-run');

    const callsAfterFail = calls.length;
    c.ok(callsAfterFail >= 1, 'failure forwarded to parent onChange');
    c.equal(calls[calls.length - 1].capabilities, 'failed', 'observer saw failed branch');

    // No-op: sending an event into the final successful preview branch.
    service.send({ type: 'parallel.send', branch: 'preview', event: { type: 'finish' } });
    c.equal(calls.length, callsAfterFail, 'send to final branch produces no notification');
    c.equal(service.children.preview, previewService, 'final branch service unchanged');

    // No-op: retrying the already-successful preview branch.
    service.send({ type: 'parallel.retry', branch: 'preview' });
    c.equal(calls.length, callsAfterFail, 'retry of successful branch produces no notification');
    c.equal(service.children.preview, previewService, 'successful sibling instance preserved');
    c.ok(service.children.preview.context === previewContext, 'successful sibling context preserved');
    c.equal(previewEntries, 1, 'successful sibling entry actions still at one');

    // Unknown branches still throw while the group is active.
    c.throws(
      () => service.send({ type: 'parallel.retry', branch: 'missing' }),
      TypeError
    );
    c.throws(
      () => service.send({ type: 'parallel.send', branch: 'missing', event: { type: 'x' } }),
      TypeError
    );

    // Retry the final failed capabilities branch.
    service.send({ type: 'parallel.retry', branch: 'capabilities' });
    const retriedService = service.children.capabilities;
    c.notEqual(retriedService, failedService, 'retry creates a new branch service');
    c.equal(retriedService.machine.current, 'checking', 'retry restarts from original initial state');
    c.equal(retriedService.context.attempt, 2, 'failed context reused as initialContext (attempt incremented)');
    c.equal(retriedService.context.lastError, 'denied', 'failure context carried into restart');
    c.equal(retriedService.context.entryType, 'parallel.retry', 'retry envelope is the entry event');
    c.equal(checkingEntries, 2, 'restart re-ran the original initial state entry once');
    c.equal(failedEntries, 1, 'old failed entry not re-run');
    c.equal(previewEntries, 1, 'sibling entry actions untouched by retry');
    c.equal(service.children.preview, previewService, 'sibling service identity survives retry');

    const callsAfterRetry = calls.length;
    c.equal(callsAfterRetry, callsAfterFail + 1, 'real retry notifies parent once');
    c.equal(calls[calls.length - 1].capabilities, 'checking', 'observer sees restarted branch');

    // No-op: retrying the now-running branch again.
    service.send({ type: 'parallel.retry', branch: 'capabilities' });
    c.equal(calls.length, callsAfterRetry, 'retry of running branch is a no-op');
    c.equal(service.children.capabilities, retriedService, 'running branch service unchanged');

    // Complete the retried branch successfully -> the group joins once.
    service.send({ type: 'parallel.send', branch: 'capabilities', event: { type: 'pass', result: 'hw-ok' } });
    c.equal(service.machine.current, 'ready', 'parent reached done target');
    c.equal(doneCalls, 1, 'group joined exactly once');
    c.equal(service.context.doneCount, 1);
    c.deepEqual(
      service.context.outcome.preview,
      { run: 1, who: 'preview' },
      'joined data keeps the untouched sibling context'
    );
    c.deepEqual(
      service.context.outcome.capabilities,
      {
        run: 1,
        attempt: 2,
        entryType: 'parallel.retry',
        lastError: 'denied',
        result: 'hw-ok'
      },
      'joined data is the retried branch context with failure history'
    );
    // The old failed service remains a distinct final service with its context.
    c.equal(failedService.machine.current, 'failed', 'old failed service stays final');
    c.equal(failedService.context.attempt, 1, 'old failed context frozen at first attempt');
    c.equal(previewEntries, 1, 'sibling entry count final');

    // --- Failure ordering: a failed branch must not stop a still-running sibling ---
    {
      let siblingEntries = 0;
      const livePreview = createMachine(
        {
          working: state(action(() => { siblingEntries++; }), transition('finish', 'ready')),
          ready: state()
        },
        (ctx = {}) => ({ ...ctx, kind: 'live-preview' })
      );
      const flakyCaps = createMachine(
        {
          checking: state(
            transition('fail', 'failed', reduce((ctx, event) => ({ ...ctx, err: event.why }))),
            transition('pass', 'ready')
          ),
          failed: state(),
          ready: state()
        },
        (ctx = {}) => ({ ...ctx, kind: 'flaky-caps', attempt: (ctx.attempt || 0) + 1 })
      );
      let miniJoins = 0;
      const miniParent = createMachine(
        {
          boot: parallel(
            { preview: livePreview, caps: flakyCaps },
            transition('done', 'ok', reduce((ctx, event) => {
              miniJoins++;
              return { ...ctx, data: event.data };
            }))
          ),
          ok: state()
        },
        (ctx = {}) => ({ ...ctx, mini: true })
      );
      const mini = interpret(miniParent, () => {});
      const livePreviewService = mini.children.preview;
      c.equal(livePreviewService.machine.current, 'working', 'mini: sibling starts running');
      c.equal(mini.children.caps.machine.current, 'checking', 'mini: caps starts running');

      mini.send({ type: 'parallel.send', branch: 'caps', event: { type: 'fail', why: 'boom' } });
      const failedCapsService = mini.children.caps;
      c.equal(failedCapsService.machine.current, 'failed', 'mini: caps fails');
      c.equal(mini.children.preview, livePreviewService, 'mini: healthy sibling keeps same service');
      c.equal(livePreviewService.machine.current, 'working', 'mini: healthy sibling not stopped by failure');
      c.equal(mini.machine.current, 'boot', 'mini: parent stays in parallel');
      c.equal(miniJoins, 0, 'mini: no join while a branch failed');

      mini.send({ type: 'parallel.send', branch: 'preview', event: 'finish' });
      c.equal(livePreviewService.machine.current, 'ready', 'mini: sibling still completes after the other failed');
      c.equal(mini.machine.current, 'boot', 'mini: no join with a failed branch outstanding');
      c.equal(miniJoins, 0);

      mini.send({ type: 'parallel.retry', branch: 'caps' });
      const retriedCapsService = mini.children.caps;
      c.notEqual(retriedCapsService, failedCapsService, 'mini: retry replaces failed service');
      c.equal(retriedCapsService.context.attempt, 2, 'mini: retry increments attempt from failed context');
      c.equal(retriedCapsService.context.err, 'boom', 'mini: failure context preserved');
      c.equal(mini.children.preview, livePreviewService, 'mini: sibling identity survives retry');
      c.equal(siblingEntries, 1, 'mini: running sibling entry action never re-run');

      mini.send({ type: 'parallel.send', branch: 'caps', event: { type: 'pass' } });
      c.equal(mini.machine.current, 'ok', 'mini: group joins after retry');
      c.equal(miniJoins, 1, 'mini: joined exactly once');
      c.deepEqual(mini.context.data.preview, { mini: true, kind: 'live-preview' }, 'mini: sibling data');
      c.deepEqual(
        mini.context.data.caps,
        { mini: true, kind: 'flaky-caps', attempt: 2, err: 'boom' },
        'mini: retried caps data carries failure history'
      );
    }
  },

  // From inside a parent onChange, synchronously leave the parallel state and
  // re-enter it (creating a brand-new group). Then release the OLD group's
  // pending Promise and drive an OLD child directly; the new group must be
  // completely unaffected and must join exactly once with its own data.
  async parent_reentry(c) {
    const capDefs = [];
    let previewLoadingEntries = 0;

    const previewMachine = createMachine(
      {
        loading: state(
          action(() => { previewLoadingEntries++; }),
          transition('tick', 'shown'),
          transition('finish', 'ready')
        ),
        shown: state(transition('finish', 'ready')),
        ready: state()
      },
      (ctx = {}) => ({ ...ctx, branch: 'preview' })
    );

    const capabilitiesMachine = createMachine(
      {
        checking: invoke(
          () => {
            const work = deferred();
            capDefs.push(work);
            return work.promise;
          },
          transition('done', 'ready', reduce((ctx, event) => ({ ...ctx, capData: event.data }))),
          transition('error', 'failed')
        ),
        ready: state(),
        failed: state()
      },
      (ctx = {}) => ({ ...ctx, branch: 'capabilities' })
    );

    let joinCount = 0;
    const parentMachine = createMachine(
      {
        boot: parallel(
          { preview: previewMachine, capabilities: capabilitiesMachine },
          transition('done', 'panel', reduce((ctx, event) => {
            joinCount++;
            return { ...ctx, newJoin: event.data, joinCount };
          })),
          transition('leave', 'away')
        ),
        panel: state(),
        away: state(transition('reopen', 'boot'))
      },
      (ctx = {}) => ({ ...ctx, session: 'reentry' })
    );

    let reentered = false;
    let observerCalls = 0;
    const log = [];
    let oldGroup = null;

    const service = interpret(parentMachine, observer => {
      observerCalls++;
      log.push({
        call: observerCalls,
        parent: observer.machine.current,
        preview: observer.children ? observer.children.preview.machine.current : null,
        capabilities: observer.children ? observer.children.capabilities.machine.current : null
      });

      // One-shot: when the first group's preview reaches `shown`, exit and
      // re-enter the parallel state synchronously inside this onChange.
      if(!reentered && observer.machine.current === 'boot' &&
        observer.children && observer.children.preview.machine.current === 'shown') {
        reentered = true;
        oldGroup = {
          children: observer.children,
          preview: observer.children.preview,
          capabilities: observer.children.capabilities
        };
        observer.send('leave');
        observer.send('reopen');
      }
    });

    c.equal(service.machine.current, 'boot', 'initial group started in boot');
    c.equal(capDefs.length, 1, 'first group created one capabilities deferred');
    c.equal(previewLoadingEntries, 1, 'first group preview entry action ran once');

    // Drive the first group's preview to `shown`; the observer performs the
    // synchronous leave + re-entry.
    service.send({ type: 'parallel.send', branch: 'preview', event: { type: 'tick' } });

    c.equal(reentered, true, 'observer performed leave/re-enter');
    c.equal(service.machine.current, 'boot', 'parent is back in a parallel boot state');
    c.ok(service.children, 'new group exposes children');
    c.notEqual(service.children.preview, oldGroup.preview, 'new preview service instance');
    c.notEqual(service.children.capabilities, oldGroup.capabilities, 'new capabilities service instance');
    c.equal(service.children.preview.machine.current, 'loading', 'new preview starts at original initial state');
    c.equal(service.children.capabilities.machine.current, 'checking', 'new capabilities starts checking');
    c.equal(previewLoadingEntries, 2, 'new group ran preview entry action once more');
    c.equal(capDefs.length, 2, 'new group created its own capabilities deferred');
    c.equal(joinCount, 0, 'neither group joined yet');

    const callsAfterReentry = observerCalls;
    c.ok(callsAfterReentry >= 3, 'reentry transitions notified the observer');
    // The observer log must show the leave (away) and the new boot group.
    c.ok(log.some(entry => entry.parent === 'away'), 'leave transition was observed');
    c.ok(log.some(entry => entry.parent === 'boot' && entry.preview === 'loading'),
      're-entered boot with fresh loading preview observed');

    // --- Release the OLD group's late Promise and operate old children ------
    capDefs[0].resolve('STALE-CAPS');
    oldGroup.preview.send({ type: 'finish' }); // old preview shown -> ready
    await flush();

    // The old services themselves still complete (their own machines are live),
    // but their callbacks belong to the detached generation.
    c.equal(oldGroup.capabilities.machine.current, 'ready', 'old caps promise completed its own child');
    c.equal(oldGroup.capabilities.context.capData, 'STALE-CAPS', 'old caps kept its payload');
    c.equal(oldGroup.preview.machine.current, 'ready', 'old preview child finished via saved handle');
    c.equal(observerCalls, callsAfterReentry, 'stale group notifications never reach parent onChange');
    c.equal(joinCount, 0, 'stale group never joins the parent');
    c.equal(service.machine.current, 'boot', 'new group still owns the parent state');
    c.equal(service.children.capabilities.machine.current, 'checking', 'new caps still waiting on its own promise');
    c.ok(service.children.capabilities !== oldGroup.capabilities, 'current caps is the new service');

    // Also exercise the saved old children map after the fact.
    c.equal(oldGroup.children.preview, oldGroup.preview, 'saved old children map remains the old group');
    c.equal(oldGroup.children.capabilities, oldGroup.capabilities);

    // --- Complete the NEW group and verify its own join --------------------
    service.send({ type: 'parallel.send', branch: 'preview', event: { type: 'tick' } });
    c.equal(service.children.preview.machine.current, 'shown');
    service.send({ type: 'parallel.send', branch: 'preview', event: { type: 'finish' } });
    c.equal(service.children.preview.machine.current, 'ready');

    capDefs[1].resolve('NEW-CAPS');
    await flush();

    c.equal(service.machine.current, 'panel', 'new group drove the parent to panel');
    c.equal(joinCount, 1, 'exactly one join across both generations');
    c.equal(service.context.joinCount, 1);
    c.deepEqual(
      service.context.newJoin.preview,
      { session: 'reentry', branch: 'preview' },
      'new join data belongs to the new preview context'
    );
    c.deepEqual(
      service.context.newJoin.capabilities,
      { session: 'reentry', branch: 'capabilities', capData: 'NEW-CAPS' },
      'new join data belongs to the new capabilities promise'
    );
    c.notEqual(
      service.context.newJoin.capabilities.capData,
      'STALE-CAPS',
      'stale payload from the old group never reaches the new join'
    );

    // Four new observer calls after the reentry snapshot: preview tick,
    // preview finish, new caps completion forwarding, and the panel transition.
    c.equal(observerCalls - callsAfterReentry, 4, 'only current-group changes notify after reentry');
    c.ok(
      log.some(entry => entry.parent === 'boot' && entry.preview === 'ready' && entry.capabilities === 'ready'),
      'observer saw the new group fully succeed'
    );
    c.ok(log.some(entry => entry.parent === 'panel'), 'observer saw the final panel transition');

    // After the new group leaves boot, children are cleared and control
    // routing no longer addresses a branch of the departed group.
    c.equal(service.children, undefined, 'children cleared after the new group joined');
    c.throws(
      () => service.send({ type: 'parallel.retry', branch: 'preview' }),
      TypeError,
      'control events after leaving parallel have no active branch table'
    );
    c.equal(joinCount, 1, 'the two generations produced exactly one join');
    c.equal(service.machine.current, 'panel', 'parent remains on panel');
  }
};
