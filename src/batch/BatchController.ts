import type { ActionImpl } from "../action/ActionImpl";
import type {
  ActionId,
  ActionStore,
  BatchItemState,
  BatchPerform,
} from "../types";

/**
 * The controller talks to the provider through this small host interface so
 * that the frozen, async execution state stays independent of React renders.
 */
export interface BatchHost {
  isBatchMode: () => boolean;
  getActions: () => ActionStore;
  getCheckedActionIds: () => ActionId[];
  /**
   * Ask for the checked set to change. In controlled mode this calls the
   * consumer's `onCheckedActionIdsChange` and the parent's next value wins;
   * in uncontrolled mode it updates the provider's internal state.
   */
  requestCheckedActionIds: (
    updater: (previous: ActionId[]) => ActionId[]
  ) => void;
  /**
   * Publish this batch's visible items and whether the batch still occupies
   * the execution slot.
   */
  publish: (items: BatchItemState[], running: boolean) => void;
}

interface BatchEntry {
  id: ActionId;
  /**
   * Registration identity frozen when the batch starts. An action that is
   * unregistered and re-registered under the same id gets a brand new
   * ActionImpl, so this reference will no longer match.
   */
  action: ActionImpl | undefined;
  /**
   * The callback frozen when the batch starts. It is never re-read from the
   * store while the batch is running.
   */
  perform: BatchPerform | undefined;
  status: BatchItemState["status"];
  error?: unknown;
}

interface ActiveBatch {
  entries: BatchEntry[];
  index: number;
  canceled: boolean;
  controller: AbortController | null;
  generation: number;
}

/**
 * Owns the lifecycle of a single batch run. One instance exists per
 * provider, which also guarantees that late settlements from a disposed
 * provider are never reported to a newly mounted one.
 */
export class BatchController {
  private host: BatchHost;
  private active: ActiveBatch | null = null;
  private disposed = false;
  /**
   * Incremented whenever this provider goes away. Async continuations
   * capture the generation they started under, so a disposed provider's
   * late settlements can never publish into a remounted provider.
   */
  private generation = 0;

  constructor(host: BatchHost) {
    this.host = host;
  }

  /** Called when the owning effect (re)attaches to a live provider. */
  activate() {
    this.disposed = false;
  }

  private visible(entries: BatchEntry[]): BatchItemState[] {
    return entries.map((entry) => ({
      id: entry.id,
      status: entry.status,
      error: entry.error,
    }));
  }

  private publish(batch: ActiveBatch, running: boolean) {
    if (this.disposed || batch.generation !== this.generation) return;
    this.host.publish(this.visible(batch.entries), running);
  }

  private finish(batch: ActiveBatch) {
    if (this.disposed || batch.generation !== this.generation) return;
    if (this.active === batch) {
      this.active = null;
    }
    this.publish(batch, false);
  }

  /**
   * Freeze the current checked actions and start walking them in check
   * order. Repeated calls while a batch is active (including a cancelled
   * batch whose in-flight promise has not settled) are ignored.
   */
  run() {
    if (this.disposed || this.active) return;
    if (!this.host.isBatchMode()) return;

    const checked = this.host.getCheckedActionIds();
    const ids: ActionId[] = [];
    for (let i = 0; i < checked.length; i++) {
      // preserve check order, but never run the same action twice in a batch
      if (ids.indexOf(checked[i]) === -1) ids.push(checked[i]);
    }
    if (!ids.length) return;

    const actions = this.host.getActions();
    const entries: BatchEntry[] = ids.map((id) => {
      const action = actions[id];
      return {
        id,
        action,
        perform:
          action &&
          typeof action.batchPerform === "function" &&
          action.children.length === 0
            ? action.batchPerform
            : undefined,
        status: "pending" as const,
      };
    });

    const batch: ActiveBatch = {
      entries,
      index: 0,
      canceled: false,
      controller: null,
      generation: this.generation,
    };
    this.active = batch;
    this.publish(batch, true);
    void this.advance(batch);
  }

  private isStillRegistered(entry: BatchEntry, actions: ActionStore) {
    return (
      entry.action !== undefined &&
      entry.perform !== undefined &&
      actions[entry.id] === entry.action
    );
  }

  private async advance(batch: ActiveBatch) {
    while (!batch.canceled && batch.index < batch.entries.length) {
      const entry = batch.entries[batch.index];

      if (!this.isStillRegistered(entry, this.host.getActions())) {
        // Unregistered, re-registered under the same id, or never eligible.
        entry.status = "skipped";
        this.publish(batch, true);
        batch.index++;
        continue;
      }

      entry.status = "running";
      const controller = new AbortController();
      batch.controller = controller;
      this.publish(batch, true);

      let failed = false;
      let error: unknown;
      try {
        // Synchronous throws are caught here; async rejections are caught
        // by awaiting a thenable. Ordinary return values are handled
        // synchronously so simple callbacks do not need a microtask.
        const result = entry.perform!({ signal: controller.signal });
        if (result && typeof result.then === "function") {
          await result;
        }
      } catch (caught) {
        failed = true;
        error = caught;
      }

      if (this.disposed || batch.generation !== this.generation) return;
      batch.controller = null;

      if (batch.canceled) {
        // A late fulfilment (or rejection) after cancellation must not
        // advance the tail, report success, or remove its check. Catch it
        // and simply release the execution slot.
        entry.status = "canceled";
        this.finish(batch);
        return;
      }

      if (failed) {
        // Stop at the failing item. The failed item and everything after it
        // stay pending in the checked set so they can be retried.
        entry.status = "failed";
        entry.error = error;
        this.finish(batch);
        return;
      }

      entry.status = "success";
      this.publish(batch, true);
      // Successful items are consumed. This only ever filters the latest
      // checked set; it must not resurrect a selection made mid-run or
      // overwrite the frozen snapshot.
      const successId = entry.id;
      this.host.requestCheckedActionIds((previous) =>
        previous.filter((id) => id !== successId)
      );
      batch.index++;
    }

    if (this.disposed || batch.generation !== this.generation) return;
    this.finish(batch);
  }

  /**
   * Abort the in-flight action and cancel the not-yet-started tail. The
   * current promise keeps occupying the execution slot until it settles.
   * Returns whether this call cancelled a batch that was still live.
   */
  cancel(): boolean {
    const batch = this.active;
    if (!batch || batch.canceled) return false;

    batch.canceled = true;
    batch.controller?.abort();

    for (let i = batch.index + 1; i < batch.entries.length; i++) {
      if (batch.entries[i].status === "pending") {
        batch.entries[i].status = "canceled";
      }
    }

    const current = batch.entries[batch.index];
    if (current && current.status === "running") {
      // Still waiting for the in-flight promise: keep the slot occupied and
      // leave its status as running until it settles (then it becomes
      // cancelled).
      this.publish(batch, true);
    } else {
      if (current && current.status === "pending") {
        current.status = "canceled";
      }
      this.finish(batch);
    }

    return true;
  }

  /** The provider is going away: abort without ever publishing again. */
  dispose() {
    this.disposed = true;
    this.generation++;
    this.active?.controller?.abort();
    this.active = null;
  }
}
