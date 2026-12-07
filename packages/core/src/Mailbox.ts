import type {
  MailboxScheduler,
  MailboxScheduleHandle,
  MailboxSchedulerInput
} from './mailboxScheduler.ts';
import { normalizeMailboxScheduler } from './mailboxScheduler.ts';

interface MailboxItem<T> {
  value: T;
  next: MailboxItem<T> | null;
}

/**
 * Options controlling a {@link Mailbox}'s cooperative execution budget.
 *
 * @public
 */
export interface MailboxOptions {
  /**
   * Maximum number of queued events a single flush segment processes before
   * the remaining queue is handed back to the scheduler.
   *
   * A value of `undefined`, `Infinity` or any non-positive/non-finite number
   * disables the budget: the mailbox drains its whole queue in one synchronous
   * flush, matching the legacy behavior.
   *
   * The budget is checked only between events, so one event's state transition
   * and its synchronous effects always run to completion as one atomic unit.
   */
  budget?: number;
  /**
   * Scheduler used to continue a flush segment after the budget is spent.
   * Accepts the full interface, a structural object with optional `cancel`,
   * or a bare scheduling function. When omitted and a finite budget is
   * configured, the actor supplies its clock timer lane.
   */
  scheduler?: MailboxSchedulerInput;
}

export class Mailbox<T> {
  private _active: boolean = false;
  private _current: MailboxItem<T> | null = null;
  private _last: MailboxItem<T> | null = null;
  private _deferred: Array<() => void> | undefined;
  private _processing = false;
  private _flushingDeferred = false;

  /** Maximum events per flush segment; `Infinity` means drain everything. */
  private readonly _budget: number;
  private readonly _scheduler: MailboxScheduler | undefined;

  /** Whether a continuation segment is currently queued with the scheduler. */
  private _flushScheduled = false;
  /** Handle returned by the scheduler for the pending continuation. */
  private _scheduledHandle: MailboxScheduleHandle | undefined;
  /**
   * Increments whenever a scheduled continuation is cancelled. The task
   * closure captures its generation and self-invalidates if it is stale
   * (e.g. a manual scheduler that cannot remove a queued task).
   */
  private _flushGeneration = 0;
  /** Set once the owning actor has dropped the mailbox for good. */
  private _disposed = false;

  constructor(
    private _process: (ev: T) => void,
    options: MailboxOptions = {}
  ) {
    const { budget, scheduler } = options;
    this._budget =
      typeof budget === 'number' && Number.isFinite(budget) && budget > 0
        ? Math.floor(budget)
        : Number.POSITIVE_INFINITY;
    this._scheduler = normalizeMailboxScheduler(scheduler);
  }

  public start() {
    this._active = true;
    this._kickFlush();
  }

  public clear(): void {
    // A pending continuation belongs to the queue being cleared: invalidate
    // it before truncating so a later scheduler advance cannot process stale
    // events. This is safe to call while a segment is on the stack (stop from
    // within a transition): the running segment finishes its current item and
    // then observes the truncated chain.
    this._cancelScheduledFlush();

    // we can't set _current to null because we might be currently processing
    // and enqueue following clear shouldn't start processing the enqueued item immediately
    if (this._current && this._processing) {
      this._current.next = null;
      this._last = this._current;
    } else {
      this._current = null;
      this._last = null;
    }
  }

  /**
   * Permanently releases the mailbox: cancels any pending continuation and
   * marks it disposed so stale scheduler tasks are no-ops. Called when the
   * owning actor completes its stop procedure.
   *
   * @internal
   */
  public dispose(): void {
    this._disposed = true;
    this.clear();
  }

  public enqueue(event: T): void {
    const enqueued = {
      value: event,
      next: null
    };

    if (this._current) {
      this._last!.next = enqueued;
      this._last = enqueued;
      return;
    }

    this._current = enqueued;
    this._last = enqueued;

    if (this._active && !this._disposed) {
      this._kickFlush();
    }
  }

  public defer(fn: () => void): void {
    if (this._processing || this._flushingDeferred) {
      (this._deferred ??= []).push(fn);
    } else {
      fn();
    }
  }

  /**
   * Starts a flush segment unless one is already running or a continuation is
   * already scheduled. This is the single entry point that pumps the queue,
   * guaranteeing parent/child sends into the same mailbox never re-enter a
   * second flush on the same call stack.
   */
  private _kickFlush(): void {
    if (this._processing || this._flushScheduled || this._disposed) {
      return;
    }
    this._runFlushSegment();
  }

  private _cancelScheduledFlush(): void {
    if (!this._flushScheduled && this._scheduledHandle === undefined) {
      return;
    }
    this._flushScheduled = false;
    const handle = this._scheduledHandle;
    this._scheduledHandle = undefined;
    // Invalidate the captured generation first so a scheduler that still
    // invokes the task (or a task from a previous mailbox incarnation) is a
    // no-op.
    this._flushGeneration++;
    if (handle !== undefined) {
      try {
        this._scheduler?.cancel(handle);
      } catch {
        // A misbehaving scheduler must not break the actor's stop path.
      }
    }
  }

  /** Schedules the next segment via the host scheduler, or drains inline. */
  private _scheduleNextFlush(): void {
    if (this._flushScheduled || this._disposed) {
      return;
    }

    const scheduler = this._scheduler;
    if (!scheduler) {
      // Budget enabled without a scheduler: keep the legacy drain behavior
      // rather than dropping the remainder of the queue.
      this._runFlushSegment();
      return;
    }

    this._flushScheduled = true;
    const generation = this._flushGeneration;
    const continuation = () => {
      if (this._disposed || generation !== this._flushGeneration) {
        return;
      }
      if (!this._flushScheduled) {
        return;
      }
      this._flushScheduled = false;
      this._scheduledHandle = undefined;
      this._runFlushSegment();
    };

    let handle: MailboxScheduleHandle | undefined;
    try {
      handle = scheduler.schedule(continuation);
    } catch {
      // If the host scheduler rejects the scheduling, fall back to draining
      // the remaining queue synchronously so no event is stranded.
      this._flushScheduled = false;
      this._scheduledHandle = undefined;
      this._runFlushSegment();
      return;
    }
    this._scheduledHandle = handle;
  }

  private _runFlushSegment(): void {
    if (!this._active || this._disposed) {
      return;
    }

    let processedInSegment = 0;

    while (this._current) {
      // atm the given _process is responsible for implementing proper try/catch handling
      // we assume here that this won't throw in a way that can affect this mailbox
      const consumed = this._current;
      this._processing = true;
      try {
        this._process(consumed.value);
      } finally {
        this._processing = false;
      }
      this._current = consumed.next;
      if (!this._current) {
        this._last = null;
      }
      this._flushDeferred();

      processedInSegment++;
      if (processedInSegment >= this._budget && this._current) {
        // The budget for this segment is spent and events remain. Yield the
        // remainder (which includes every event already linked before the
        // yield) to the host scheduler; events enqueued while waiting append
        // after them and stay FIFO.
        this._scheduleNextFlush();
        return;
      }
    }
    this._last = null;
  }

  private _flushDeferred(): void {
    if (!this._flushingDeferred && this._deferred) {
      this._flushingDeferred = true;
      try {
        for (let i = 0; i < this._deferred.length; i++) {
          this._deferred[i]();
        }
      } finally {
        this._deferred = undefined;
        this._flushingDeferred = false;
      }
    }
  }
}
