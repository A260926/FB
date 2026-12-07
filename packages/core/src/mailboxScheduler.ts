import type { Clock } from './system.ts';

/**
 * Opaque handle identifying a scheduled mailbox flush. The handle's shape is
 * owned by the {@link MailboxScheduler}; mailbox code never inspects it.
 *
 * @public
 */
export type MailboxScheduleHandle = unknown;

/**
 * A replaceable scheduler that decides when a budget-limited mailbox resumes
 * processing the events left in its queue.
 *
 * @remarks
 * When an actor is configured with a `mailboxBudget`, one flush processes at
 * most that many events (a single event's transition and its synchronous
 * effects are never split). If the queue still contains events after the
 * budget is spent, the mailbox hands the remaining work to the scheduler by
 * calling {@link MailboxScheduler.schedule} with the next flush. The host can
 * then run other tasks, paint, or advance a manual test clock before the next
 * segment.
 *
 * Every scheduled flush is cancellable: when the owning actor stops while a
 * flush is pending, the mailbox calls {@link MailboxScheduler.cancel} with
 * the returned handle, so the stale segment can never run against a stopped
 * actor (or a later incarnation with the same actor id).
 *
 * @public
 */
export interface MailboxScheduler {
  /**
   * Schedules `flush` to run in a later host turn. Returns an opaque handle
   * used to cancel the scheduling through {@link MailboxScheduler.cancel}.
   */
  schedule(flush: () => void): MailboxScheduleHandle;
  /**
   * Cancels a previously scheduled flush. Implementations must treat handles
   * that are unknown, already cancelled, or whose task already ran as no-ops.
   */
  cancel(handle: MailboxScheduleHandle): void;
}

/**
 * Structural scheduler shape accepted by actor options: `cancel` is optional
 * because a scheduler that cannot remove a task is still safe — the mailbox
 * additionally invalidates stale continuations with a generation token.
 *
 * @public
 */
export interface MailboxSchedulerLike {
  schedule(flush: () => void): MailboxScheduleHandle | void;
  cancel?(handle: MailboxScheduleHandle): void;
}

/**
 * A bare-function scheduler: receives the next flush and may return a
 * cancellation callback.
 *
 * @public
 */
export type MailboxSchedulerFunction = (
  flush: () => void
) => void | (() => void);

/** Anything accepted as the `mailboxScheduler` actor option. @public */
export type MailboxSchedulerInput =
  | MailboxScheduler
  | MailboxSchedulerLike
  | MailboxSchedulerFunction;

/**
 * A deterministic, manually advanced scheduler for tests and controlled
 * hosts. Scheduled flushes stay queued until {@link ManualMailboxScheduler.runNext}
 * or {@link ManualMailboxScheduler.runAll} is called — no real timers or
 * sleeps are involved.
 *
 * @example
 *
 * ```ts
 * const scheduler = new ManualMailboxScheduler();
 * const actor = createActor(machine, {
 *   mailboxBudget: 2,
 *   mailboxScheduler: scheduler
 * });
 * actor.start();
 * actor.send({ type: 'TICK' }); // processes at most 2 events
 * expect(actor.getSnapshot().context.count).toBe(2);
 * scheduler.runNext(); // advance exactly one more flush segment
 * expect(actor.getSnapshot().context.count).toBe(4);
 * ```
 *
 * @public
 */
export class ManualMailboxScheduler implements MailboxScheduler {
  private _tasks: Array<{
    id: number;
    task: () => void;
    cancelled: boolean;
  }> = [];
  private _nextId = 1;

  /** Schedules `flush` and returns its numeric handle. */
  public schedule(flush: () => void): number {
    const id = this._nextId++;
    this._tasks.push({ id, task: flush, cancelled: false });
    return id;
  }

  /** Marks the task identified by `handle` as cancelled. */
  public cancel(handle: MailboxScheduleHandle): void {
    const id = handle as number;
    const entry = this._tasks.find((task) => task.id === id);
    if (entry) {
      entry.cancelled = true;
    }
  }

  /** Number of queued tasks that have not been cancelled. */
  public get pendingCount(): number {
    return this._tasks.reduce(
      (count, task) => count + (task.cancelled ? 0 : 1),
      0
    );
  }

  /** Whether any non-cancelled task is waiting. */
  public get hasPending(): boolean {
    return this.pendingCount > 0;
  }

  /**
   * Runs the oldest pending task in FIFO order. Cancelled entries ahead of
   * it are discarded. A task scheduled while the chosen task runs is left
   * queued for the next call.
   *
   * @returns `true` if a task was run, `false` when nothing is pending.
   */
  public runNext(): boolean {
    while (this._tasks.length > 0) {
      const entry = this._tasks.shift()!;
      if (entry.cancelled) {
        continue;
      }
      entry.task();
      return true;
    }
    return false;
  }

  /**
   * Runs every queued task in FIFO order, including tasks appended by the
   * running tasks themselves (so a budgeted self-send chain can be drained
   * to completion in one call). Cancelled entries are skipped.
   *
   * @returns The number of tasks actually run.
   */
  public runAll(): number {
    let ran = 0;
    while (this._tasks.length > 0) {
      const entry = this._tasks.shift()!;
      if (entry.cancelled) {
        continue;
      }
      // Remove before invoking (shift above) so cancellation requested from
      // inside the task cannot leave a stale entry behind. Tasks scheduled by
      // `entry.task()` are appended and visited by the loop in order.
      entry.task();
      ran++;
    }
    return ran;
  }

  /** Cancels and drops every queued task. */
  public clear(): void {
    this._tasks.length = 0;
  }
}

/** Creates a new {@link ManualMailboxScheduler}. @public */
export function createManualMailboxScheduler(): ManualMailboxScheduler {
  return new ManualMailboxScheduler();
}

/**
 * Adapts an actor {@link Clock} to the mailbox scheduler interface: flush
 * continuations run on the clock's timer lane with a zero delay, so a
 * `SimulatedClock` can drive budgeted flushes deterministically as well.
 *
 * @internal
 */
export function createClockMailboxScheduler(clock: Clock): MailboxScheduler {
  return {
    schedule(flush: () => void): MailboxScheduleHandle {
      return clock.setTimeout(flush, 0);
    },
    cancel(handle: MailboxScheduleHandle): void {
      if (handle !== undefined && handle !== null) {
        clock.clearTimeout(handle as ReturnType<Clock['setTimeout']>);
      }
    }
  };
}

/**
 * Normalizes any supported scheduler option into the full interface.
 *
 * The mailbox's generation token makes a missing or non-functional `cancel`
 * safe: a stale continuation that the host still invokes is a no-op.
 *
 * @internal
 */
export function normalizeMailboxScheduler(
  input: MailboxSchedulerInput | undefined
): MailboxScheduler | undefined {
  if (input === undefined || input === null) {
    return undefined;
  }

  if (typeof input === 'function') {
    const schedulerFunction = input as MailboxSchedulerFunction;
    return {
      schedule(flush) {
        const cancellation = schedulerFunction(flush);
        return typeof cancellation === 'function' ? cancellation : undefined;
      },
      cancel(handle) {
        if (typeof handle === 'function') {
          (handle as () => void)();
        }
      }
    };
  }

  const schedulerLike = input as MailboxSchedulerLike;
  return {
    schedule(flush) {
      return schedulerLike.schedule(flush);
    },
    cancel(handle) {
      schedulerLike.cancel?.(handle);
    }
  };
}

/** Resolved mailbox configuration carried by an actor or system. @internal */
export interface ResolvedMailboxConfig {
  /** Positive integer budget, or `undefined` when budgeting is disabled. */
  budget: number | undefined;
  /** Raw scheduler input (normalized per mailbox when it is created). */
  scheduler: MailboxSchedulerInput | undefined;
}

/**
 * Reads mailbox execution-budget configuration from actor options.
 *
 * Supports the documented flat options (`mailboxBudget`, `mailboxScheduler`),
 * the grouped `mailbox` object, and a few descriptive aliases so callers and
 * tests using either naming convention wire the same behavior. Flat options
 * take precedence over the grouped object.
 *
 * @internal
 */
export function resolveMailboxConfigFromOptions(
  options: Record<string, unknown> | undefined
): ResolvedMailboxConfig {
  if (!options) {
    return { budget: undefined, scheduler: undefined };
  }

  const grouped = options.mailbox as
    | {
        budget?: unknown;
        maxEvents?: unknown;
        maxEventsPerFlush?: unknown;
        scheduler?: MailboxSchedulerInput;
      }
    | undefined;

  const budgetRaw =
    options.mailboxBudget ??
    options.budget ??
    options.executionBudget ??
    options.eventBudget ??
    options.maxEvents ??
    options.maxEventsPerFlush ??
    options.maxEventsPerSegment ??
    options.eventsPerFlush ??
    grouped?.budget ??
    grouped?.maxEvents ??
    grouped?.maxEventsPerFlush;

  const schedulerRaw =
    (options.mailboxScheduler as MailboxSchedulerInput | undefined) ??
    (options.mailboxSchedulerImpl as MailboxSchedulerInput | undefined) ??
    (options.scheduler as MailboxSchedulerInput | undefined) ??
    grouped?.scheduler;

  const budget =
    typeof budgetRaw === 'number' && Number.isFinite(budgetRaw) && budgetRaw > 0
      ? Math.floor(budgetRaw)
      : undefined;

  return { budget, scheduler: schedulerRaw };
}
