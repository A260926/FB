import { describe, it, expect, vi } from 'vitest';
import {
  createActor,
  createMachine,
  ManualMailboxScheduler,
  type InspectionEvent
} from '../src/index.ts';
import { Mailbox } from '../src/Mailbox.ts';
import { ManualMailboxScheduler as ManualSchedulerFromModule } from '../src/mailboxScheduler.ts';

/**
 * A self-chaining machine: every TICK increments the snapshot counter and
 * sends another TICK to itself through the actor mailbox until `max` ticks
 * have been processed. The chain therefore consists of real mailbox events
 * (not folded internal raises), exactly the long self-send chain the budget
 * is meant to split.
 */
function createChainMachine(max: number, log: number[]) {
  let processed = 0;
  return createMachine({
    id: 'chain',
    initial: 'loop',
    context: { ticks: 0 },
    states: {
      loop: {
        on: {
          TICK: ({ context, self }, enq) => {
            processed += 1;
            log.push(processed);
            const ticks = context.ticks + 1;
            if (processed < max) {
              enq.sendTo(self, { type: 'TICK' });
            }
            return { context: { ticks } };
          },
          MANUAL: ({ context }) => {
            log.push(-1);
            return { context: { ticks: context.ticks + 1 } };
          }
        }
      }
    }
  });
}

function collectTransitions(inspection: InspectionEvent[], actorId: string) {
  return inspection.filter(
    (
      event
    ): event is Extract<InspectionEvent, { type: '@xstate.transition' }> =>
      event.type === '@xstate.transition' &&
      (event.actorRef as unknown as { id: string }).id === actorId
  );
}

describe('mailbox execution budget — actor segments', () => {
  it('keeps the existing fully synchronous drain when no budget is configured', () => {
    const log: number[] = [];
    const actor = createActor(createChainMachine(6, log), {
      id: 'chain-sync'
    });
    actor.start();

    // One send drains the entire self-send chain on the same call stack,
    // exactly as before the budget feature existed.
    actor.send({ type: 'TICK' });

    expect(log).toEqual([1, 2, 3, 4, 5, 6]);
    expect(actor.getSnapshot().context.ticks).toBe(6);
    actor.stop();
  });

  it('processes at most the budgeted events per flush and yields to the manual scheduler', () => {
    const scheduler = new ManualMailboxScheduler();
    const log: number[] = [];
    const inspection: InspectionEvent[] = [];
    const machine = createChainMachine(6, log);
    const actor = createActor(machine, {
      id: 'chain-budget',
      mailboxBudget: 2,
      mailboxScheduler: scheduler,
      inspect: (event) => inspection.push(event)
    });
    actor.start();
    inspection.length = 0; // drop init/topology noise for this assertion

    // The send call drives the first segment synchronously and returns once
    // the budget is spent; the remainder waits in the scheduler.
    actor.send({ type: 'TICK' });

    expect(log).toEqual([1, 2]);
    expect(actor.getSnapshot().context.ticks).toBe(2);
    expect(scheduler.pendingCount).toBe(1);
    let transitions = collectTransitions(inspection, 'chain-budget');
    expect(transitions.map((t) => t.event.type)).toEqual(['TICK', 'TICK']);
    // Each processed TICK recorded its self-send in the inspection `sent` facet.
    expect(transitions.every((t) => t.sent.length === 1)).toBe(true);
    expect(transitions[0].sent[0].event).toMatchObject({ type: 'TICK' });

    scheduler.runNext();
    expect(log).toEqual([1, 2, 3, 4]);
    expect(actor.getSnapshot().context.ticks).toBe(4);
    expect(scheduler.pendingCount).toBe(1);
    transitions = collectTransitions(inspection, 'chain-budget');
    expect(transitions.map((t) => t.event.type)).toEqual([
      'TICK',
      'TICK',
      'TICK',
      'TICK'
    ]);

    scheduler.runNext();
    expect(log).toEqual([1, 2, 3, 4, 5, 6]);
    expect(actor.getSnapshot().context.ticks).toBe(6);
    expect(scheduler.pendingCount).toBe(0);
    transitions = collectTransitions(inspection, 'chain-budget');
    expect(transitions.map((t) => t.event.type)).toHaveLength(6);

    // Draining an idle scheduler runs nothing and the chain stays complete.
    expect(scheduler.runNext()).toBe(false);
    expect(log).toHaveLength(6);
    actor.stop();
  });

  it('keeps FIFO order: events queued before a yield precede events arriving while waiting', () => {
    const scheduler = new ManualMailboxScheduler();
    const inspection: InspectionEvent[] = [];
    const log: number[] = [];
    // Long chain (budget 1 => one event per segment).
    const machine = createChainMachine(8, log);
    const actor = createActor(machine, {
      id: 'fifo',
      mailboxBudget: 1,
      mailboxScheduler: scheduler,
      inspect: (event) => inspection.push(event)
    });
    actor.start();
    inspection.length = 0;

    // First segment: the external TICK (processing #1) queues its self-TICK
    // and the segment yields with that pre-yield event pending.
    actor.send({ type: 'TICK' });
    expect(log).toEqual([1]);
    expect(scheduler.pendingCount).toBe(1);

    // A new event arrives AFTER the yield while the continuation is waiting.
    actor.send({ type: 'MANUAL' });
    expect(log).toEqual([1]); // nothing new processed: one flush is already scheduled
    expect(scheduler.pendingCount).toBe(1);

    const order: string[] = [];
    const step = () => {
      const before = collectTransitions(inspection, 'fifo').length;
      scheduler.runNext();
      const added = collectTransitions(inspection, 'fifo').slice(before);
      for (const t of added) order.push(t.event.type);
    };

    // Segment 2 runs the self-TICK already queued before the yield.
    step();
    expect(order).toEqual(['TICK']);
    expect(log).toEqual([1, 2]);

    // Segment 3 runs the post-yield MANUAL before the newer self-TICK it
    // could not have overtaken.
    step();
    expect(order).toEqual(['TICK', 'MANUAL']);
    expect(log).toEqual([1, 2, -1]);

    // Drain the rest of the self-chain.
    while (scheduler.hasPending) {
      step();
    }
    const types = collectTransitions(inspection, 'fifo').map(
      (t) => t.event.type
    );
    // The MANUAL is the 3rd processed event overall; the chain's 8 TICK
    // handlers all run (external + 7 self-sent), with MANUAL inserted after
    // the pre-yield self-TICK and before the self-TICKs it could not overtake.
    expect(types.indexOf('MANUAL')).toBe(2);
    expect(types).toEqual([
      'TICK', // external
      'TICK', // pre-yield self (queued before the first yield)
      'MANUAL', // post-yield arrival
      'TICK',
      'TICK',
      'TICK',
      'TICK',
      'TICK',
      'TICK'
    ]);
    actor.stop();
  });
});

describe('mailbox budget — stop and incarnation safety', () => {
  it('cancels the pending flush on stop and releases resources', () => {
    const scheduler = new ManualMailboxScheduler();
    const inspection: InspectionEvent[] = [];
    const log: number[] = [];
    const complete = vi.fn();
    const machine = createChainMachine(20, log);
    const actor = createActor(machine, {
      id: 'stop-me',
      mailboxBudget: 1,
      mailboxScheduler: scheduler,
      inspect: (event) => inspection.push(event)
    });
    actor.subscribe({ complete });
    actor.start();
    inspection.length = 0;

    actor.send({ type: 'TICK' });
    expect(log).toEqual([1]);
    expect(scheduler.pendingCount).toBe(1);

    actor.stop();

    // The scheduled continuation was cancelled: no chain event ran after stop.
    expect(log).toEqual([1]);
    expect(scheduler.pendingCount).toBe(0);
    expect((actor as unknown as { mailbox?: unknown }).mailbox).toBeUndefined();
    expect(complete).toHaveBeenCalledTimes(1);

    // Advancing the manual scheduler after stop runs no stale segment.
    expect(scheduler.runAll()).toBe(0);
    expect(log).toEqual([1]);

    const typesAfterStop = collectTransitions(inspection, 'stop-me').map(
      (t) => t.event.type
    );
    // Only the first TICK and the terminal stop transition were inspected;
    // no leftover chain TICK produced a transition/action record.
    expect(typesAfterStop).toEqual(['TICK', 'xstate.stop']);
  });

  it('does not let a same-id new instance inherit the old scheduled task', () => {
    const scheduler = new ManualMailboxScheduler();
    const oldLog: number[] = [];
    const newLog: number[] = [];

    const oldActor = createActor(createChainMachine(20, oldLog), {
      id: 'same-id',
      mailboxBudget: 1,
      mailboxScheduler: scheduler
    });
    oldActor.start();
    oldActor.send({ type: 'TICK' });
    expect(oldLog).toEqual([1]);
    oldActor.stop();
    expect(scheduler.pendingCount).toBe(0);

    // A new incarnation with the same actor id and the same manual scheduler.
    const newActor = createActor(createChainMachine(20, newLog), {
      id: 'same-id',
      mailboxBudget: 1,
      mailboxScheduler: scheduler
    });
    newActor.start();
    newActor.send({ type: 'TICK' });
    expect(newLog).toEqual([1]);

    // The queue still holds the old cancelled entry (or none); advancing
    // must drive ONLY the new actor's segment.
    scheduler.runNext();
    expect(newLog).toEqual([1, 2]);
    expect(oldLog).toEqual([1]);

    scheduler.runAll();
    // The new chain completes; the old incarnation never processes again.
    expect(newLog).toHaveLength(20);
    expect(oldLog).toEqual([1]);
    newActor.stop();
  });

  it('is safe with a scheduler that cannot cancel (generation guard)', () => {
    // A minimal manual scheduler with no cancel support: queued tasks stay
    // callable even after stop. The mailbox generation token must neutralize
    // the stale continuation.
    const queue: Array<() => void> = [];
    const nonCancellingScheduler = {
      schedule(fn: () => void) {
        queue.push(fn);
      }
    };
    const log: number[] = [];
    const inspection: InspectionEvent[] = [];
    const actor = createActor(createChainMachine(20, log), {
      id: 'no-cancel',
      mailboxBudget: 1,
      mailboxScheduler: nonCancellingScheduler,
      inspect: (event) => inspection.push(event)
    });
    actor.start();
    inspection.length = 0;
    actor.send({ type: 'TICK' });
    expect(log).toEqual([1]);
    expect(queue).toHaveLength(1);

    actor.stop();
    // The host (test) later drains its queue anyway.
    for (const task of [...queue]) {
      task();
    }
    expect(log).toEqual([1]);
    const types = collectTransitions(inspection, 'no-cancel').map(
      (t) => t.event.type
    );
    expect(types).toEqual(['TICK', 'xstate.stop']);
  });
});

describe('mailbox budget — parent/child interaction', () => {
  it('keeps parent/child crossings FIFO and never re-enters the same mailbox', () => {
    const scheduler = new ManualMailboxScheduler();
    const trace: string[] = [];

    // Child: replies PONG to its parent for every PING it receives.
    const childMachine = createMachine({
      id: 'child',
      initial: 'wait',
      states: {
        wait: {
          on: {
            PING: ({ parent }, enq) => {
              trace.push('child:PING');
              enq.sendTo(parent, { type: 'PONG' });
            }
          }
        }
      }
    });

    // Parent: START spawns the child and sends the first PING; each PONG
    // triggers one more PING until two rounds are complete. The context patch
    // on every PONG keeps the transition observable even on the final round.
    const parentMachine = createMachine({
      id: 'parent',
      initial: 'idle',
      context: { child: undefined as unknown as { id: string }, pongs: 0 },
      states: {
        idle: {
          on: {
            START: (_args, enq) => {
              const child = enq.spawn(childMachine, { id: 'child' });
              enq.sendTo(child, { type: 'PING' });
              return { context: { child } };
            },
            PONG: ({ context }, enq) => {
              const pongs = context.pongs + 1;
              trace.push('parent:PONG');
              if (pongs < 2) {
                enq.sendTo(context.child as never, { type: 'PING' });
              }
              return { context: { pongs } };
            }
          }
        }
      }
    });

    const inspection: InspectionEvent[] = [];
    const parent = createActor(parentMachine, {
      id: 'parent',
      mailboxBudget: 1,
      mailboxScheduler: scheduler,
      inspect: (event) => inspection.push(event)
    });
    parent.start();
    inspection.length = 0;

    // The START segment processes only START (budget 1). Its effects spawn
    // and start the child and deliver the first PING; the child's first
    // segment runs synchronously inside the effect turn and queues the PONG
    // behind the in-flight START item in the PARENT mailbox. The parent's
    // PONG segment is therefore the scheduler's first pending task.
    parent.send({ type: 'START' });
    expect(trace).toEqual(['child:PING']);
    expect(scheduler.pendingCount).toBe(1);
    expect(parent.getSnapshot().children.child).toBeDefined();

    // Advance the parent's PONG #1 segment. The reverse PING crosses into
    // the child and its PONG #2 is appended to the parent queue while the
    // PONG #1 segment is still finishing; budget yields once.
    scheduler.runNext();
    expect(trace).toEqual(['child:PING', 'parent:PONG', 'child:PING']);
    expect(scheduler.pendingCount).toBe(1);

    // Advance PONG #2; the exchange is bounded and drains cleanly.
    scheduler.runNext();
    expect(trace).toEqual([
      'child:PING',
      'parent:PONG',
      'child:PING',
      'parent:PONG'
    ]);
    expect(scheduler.pendingCount).toBe(0);
    expect(scheduler.runNext()).toBe(false);

    // Every crossing was inspected exactly once per actor (the child's
    // 'xstate.init' transition from its spawn is excluded).
    const childTypes = collectTransitions(inspection, 'child')
      .map((t) => t.event.type)
      .filter((type) => type !== 'xstate.init');
    const parentTypes = collectTransitions(inspection, 'parent').map(
      (t) => t.event.type
    );
    expect(childTypes).toEqual(['PING', 'PING']);
    expect(parentTypes).toEqual(['START', 'PONG', 'PONG']);

    parent.stop();
  });

  it('notifies the parent when a budgeted spawned child completes across segments', () => {
    const scheduler = new ManualMailboxScheduler();
    const childLog: number[] = [];
    const inspection: InspectionEvent[] = [];
    let childRef:
      | { getSnapshot(): { status: string; value: string } }
      | undefined;

    // Child runs a 3-tick self chain then reaches a final state. Its budget
    // is 1, so completion happens only after manual advances.
    const childMachine = createMachine({
      id: 'worker',
      initial: 'work',
      states: {
        work: {
          on: {
            TICK: (args: any, enq: any) => {
              childLog.push(childLog.length + 1);
              if (childLog.length < 3) {
                enq.sendTo(args.self, { type: 'TICK' });
              } else {
                enq.sendTo(args.self, { type: 'FINISH' });
              }
            },
            FINISH: { target: 'done' }
          }
        },
        done: { type: 'final' }
      }
    });

    const parentMachine = createMachine({
      id: 'comp-parent',
      initial: 'working',
      states: {
        working: {
          entry: (_args, enq) => {
            childRef = enq.spawn(childMachine, {
              id: 'worker'
            }) as typeof childRef;
            enq.sendTo(childRef as never, { type: 'TICK' });
          },
          on: {
            'xstate.done.actor': {
              matches: { actorId: 'worker' },
              target: 'finished'
            }
          }
        },
        finished: { type: 'final' }
      }
    });

    const parent = createActor(parentMachine, {
      id: 'comp-parent',
      mailboxBudget: 1,
      mailboxScheduler: scheduler,
      inspect: (event) => inspection.push(event)
    });
    parent.start();

    // The first TICK segment ran synchronously while the child started during
    // the parent's initial effects; two more TICK segments and the FINISH
    // segment remain to be advanced manually.
    expect(childLog).toEqual([1]);
    expect(childRef?.getSnapshot().value).toBe('work');
    expect(parent.getSnapshot().value).toBe('working');
    expect(scheduler.pendingCount).toBe(1);

    scheduler.runNext(); // child TICK #2
    expect(childLog).toEqual([1, 2]);
    expect(childRef?.getSnapshot().value).toBe('work');
    expect(parent.getSnapshot().value).toBe('working');

    scheduler.runNext(); // child TICK #3 -> queues FINISH
    expect(childLog).toEqual([1, 2, 3]);
    expect(childRef?.getSnapshot().value).toBe('work');
    expect(parent.getSnapshot().value).toBe('working');

    scheduler.runNext(); // child FINISH -> final -> done notification -> parent
    expect(childLog).toEqual([1, 2, 3]);
    expect(childRef?.getSnapshot().status).toBe('done');
    expect(parent.getSnapshot().value).toBe('finished');
    expect(parent.getSnapshot().status).toBe('done');
    expect(scheduler.pendingCount).toBe(0);

    // The parent's transition on the child completion is inspected with the
    // done actor event carrying the child id.
    const parentDoneTransition = collectTransitions(
      inspection,
      'comp-parent'
    ).find((t) => t.event.type === 'xstate.done.actor');
    expect(parentDoneTransition).toBeDefined();
    expect((parentDoneTransition!.event as { actorId?: string }).actorId).toBe(
      'worker'
    );

    parent.stop();
  });
});

describe('Mailbox unit behavior', () => {
  it('re-exports the same manual scheduler class from the entry point', () => {
    expect(ManualSchedulerFromModule).toBe(ManualMailboxScheduler);
    const scheduler = new ManualSchedulerFromModule();
    expect(scheduler).toBeInstanceOf(ManualMailboxScheduler);
    expect(scheduler.pendingCount).toBe(0);
  });

  it('processes a linked self-chain synchronously when no budget is set', () => {
    const processed: number[] = [];
    let mailbox: Mailbox<number>;
    mailbox = new Mailbox<number>((event) => {
      processed.push(event);
      if (event < 3) {
        mailbox.enqueue(event + 1);
      }
    });
    mailbox.start();
    mailbox.enqueue(1);
    expect(processed).toEqual([1, 2, 3]);
  });

  it('splits a chain into budgeted segments with a manual scheduler', () => {
    const scheduler = new ManualMailboxScheduler();
    const processed: number[] = [];
    const mailbox = new Mailbox<number>(
      (event) => {
        processed.push(event);
        if (event < 6) {
          mailbox.enqueue(event + 1);
        }
      },
      { budget: 2, scheduler }
    );
    mailbox.start();
    mailbox.enqueue(1);
    expect(processed).toEqual([1, 2]);
    expect(scheduler.pendingCount).toBe(1);

    scheduler.runNext();
    expect(processed).toEqual([1, 2, 3, 4]);
    scheduler.runNext();
    expect(processed).toEqual([1, 2, 3, 4, 5, 6]);
    expect(scheduler.pendingCount).toBe(0);
  });

  it('orders pre-yield queued items before post-yield arrivals', () => {
    const scheduler = new ManualMailboxScheduler();
    const processed: string[] = [];
    const mailbox = new Mailbox<string>(
      (event) => {
        processed.push(event);
        if (event === 'a') {
          // Already linked before the budget yield.
          mailbox.enqueue('b');
          mailbox.enqueue('c');
        }
      },
      { budget: 1, scheduler }
    );
    mailbox.start();
    mailbox.enqueue('a');
    expect(processed).toEqual(['a']);

    // Arrives while the continuation for [b, c] is waiting.
    mailbox.enqueue('d');

    scheduler.runNext();
    expect(processed).toEqual(['a', 'b']);
    scheduler.runNext();
    expect(processed).toEqual(['a', 'b', 'c']);
    scheduler.runNext();
    expect(processed).toEqual(['a', 'b', 'c', 'd']);
  });

  it('cancels a pending continuation on clear and neutralizes non-cancelling schedulers', () => {
    const queue: Array<() => void> = [];
    const scheduler = { schedule: (fn: () => void) => queue.push(fn) };
    const processed: number[] = [];
    const mailbox = new Mailbox<number>(
      (event) => {
        processed.push(event);
        if (event < 4) {
          mailbox.enqueue(event + 1);
        }
      },
      { budget: 1, scheduler }
    );
    mailbox.start();
    mailbox.enqueue(1);
    expect(processed).toEqual([1]);
    expect(queue).toHaveLength(1);

    mailbox.clear();
    // A scheduler without cancel still holds the task; invoking it must be a no-op.
    for (const task of [...queue]) {
      task();
    }
    expect(processed).toEqual([1]);

    // The mailbox can still serve a stop event enqueued after clear.
    mailbox.enqueue(99);
    expect(processed).toEqual([1, 99]);
    mailbox.dispose();
  });
});
