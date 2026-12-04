/**
 * layout-history.ts 14.1.1
 * Copyright (c) 2021-2026 Alain Dumesny - see GridStack root license
 *
 * Optional, element-preserving layout history for a fixed-column GridStack tree
 * (mode 'top' or 'float', existing root + sub grids only).
 *
 * A history step records the before/after layout and owning grid of every panel
 * that actually moved during one user gesture (one drag/resize, including the
 * collision chain and cross-grid transfers) or one synchronous {@link LayoutHistory.run}
 * block. Replay moves the SAME panel elements (and their content sub-trees) back to
 * recorded rectangles/grids - it never saves/restores content or rebuilds widgets, so
 * live control state (input values, installed listeners, players, ...) is preserved.
 */

import { Utils } from './utils';
import type { GridStack } from './gridstack';
import type { GridItemHTMLElement, GridStackNode } from './types';

/** Direction of a successful replay, reported in the `historychange` event detail. */
export type LayoutHistoryReason = 'undo' | 'redo';

/** Detail payload of the root grid's `historychange` CustomEvent. */
export interface LayoutHistoryChangeDetail {
  reason: LayoutHistoryReason;
  canUndo: boolean;
  canRedo: boolean;
}

/** Options for {@link GridStack.enableHistory}. */
export interface LayoutHistoryOptions {
  /** Maximum number of kept undo steps (default: unlimited). */
  maxSteps?: number;
}

/**
 * One recorded panel state. The element is the stable identity; `grid` is the
 * owning GridStack instance in the tree and x/y/w/h are grid coordinates.
 * @internal used between LayoutHistory and GridStack._historyApply
 */
export type HistoryPanelState = {
  el: GridItemHTMLElement;
  grid: GridStack;
  x: number;
  y: number;
  w: number;
  h: number;
};

/** A single panel whose layout and/or ownership changed inside one step. */
interface PanelChange {
  el: GridItemHTMLElement;
  before: HistoryPanelState;
  after: HistoryPanelState;
}

/** One atomic history step (a gesture or a run() block). */
interface HistoryEntry {
  id: number;
  changes: PanelChange[];
}

interface Transaction {
  kind: 'gesture' | 'run';
  before: Map<GridItemHTMLElement, HistoryPanelState>;
}

/**
 * Collect every grid in the tree rooted at `root` (root first, then sub grids
 * referenced by host nodes). Sub grids are never created/destroyed by history.
 */
export function collectGridTree(root: GridStack): GridStack[] {
  const grids: GridStack[] = [];
  const seen = new Set<GridStack>();
  const walk = (g: GridStack | undefined): void => {
    if (!g || seen.has(g)) return;
    seen.add(g);
    grids.push(g);
    g.engine.nodes.forEach(n => {
      if (n.subGrid && n.subGrid !== g) walk(n.subGrid);
    });
  };
  walk(root);
  return grids;
}

function sameSnapshotPos(a: HistoryPanelState, x: number, y: number, w: number, h: number): boolean {
  return a.x === x && a.y === y && a.w === w && a.h === h;
}

/**
 * Layout history for one GridStack tree. Obtain an instance with
 * `rootGrid.enableHistory()`. All grids (root and existing sub grids) share it.
 */
export class LayoutHistory {
  private _past: HistoryEntry[] = [];
  private _future: HistoryEntry[] = [];
  private _tx: Transaction | null = null;
  private _seq = 0;
  private readonly _maxSteps: number;

  /** @internal history is always bound to the outermost root grid */
  constructor(public readonly root: GridStack, options: LayoutHistoryOptions = {}) {
    this._maxSteps = options.maxSteps && options.maxSteps > 0 ? options.maxSteps : Number.MAX_SAFE_INTEGER;
  }

  /** Whether an undo step is currently available. */
  public get canUndo(): boolean { return this._past.length > 0; }

  /** Whether a redo step is currently available. */
  public get canRedo(): boolean { return this._future.length > 0; }

  /**
   * True while a gesture or a synchronous run() block is in progress. Replay
   * (undo/redo) is refused while busy so transactions never nest.
   */
  public get busy(): boolean { return this._tx !== null; }

  /**
   * Run a synchronous block of grid operations (e.g. `update()`,
   * `removeWidget(el, false)`, DOM re-parenting and `makeWidget()`) and record
   * the net before/after layout as a SINGLE history step. Programmatic calls made
   * outside `run()` are not recorded. If a gesture transaction is already open
   * (e.g. called from a drag handler) the block joins that gesture step instead.
   * Returns the value returned by `fn`.
   */
  public run<T>(fn: () => T): T {
    if (this._tx) {
      // Nested/joined execution: the outer transaction owns the history entry.
      return fn();
    }
    const tx: Transaction = { kind: 'run', before: this._capture() };
    this._tx = tx;
    let result: T;
    try {
      result = fn();
    } catch (e) {
      this._tx = null;
      throw e;
    }
    this._tx = null;
    this._commit(tx);
    return result;
  }

  /**
   * Replay the latest recorded step backwards. Returns false (and changes
   * nothing) when a gesture/run is active, there is no step, or the current tree
   * has drifted so the restore would conflict with panels placed outside the step.
   */
  public undo(): boolean {
    return this._replay('undo');
  }

  /**
   * Replay the next undone step forwards, with the same atomic validation as
   * {@link undo}.
   */
  public redo(): boolean {
    return this._replay('redo');
  }

  /** @internal called by GridStack when a drag/resize gesture starts (idempotent per gesture). */
  public gestureBegin(): void {
    if (this._tx) return;
    this._tx = { kind: 'gesture', before: this._capture() };
  }

  /** @internal called by GridStack once a drag/resize gesture has committed its layout. */
  public gestureEnd(): void {
    const tx = this._tx;
    if (!tx || tx.kind !== 'gesture') return;
    this._tx = null;
    this._commit(tx);
  }

  /** @internal discard an open gesture transaction without recording (cancel/abort paths). */
  public gestureCancel(): void {
    if (this._tx?.kind === 'gesture') this._tx = null;
  }

  // ---------------------------------------------------------------------------
  // capture / diff / commit
  // ---------------------------------------------------------------------------

  /** Snapshot every panel (engine node + element) across the whole grid tree. */
  private _capture(): Map<GridItemHTMLElement, HistoryPanelState> {
    const map = new Map<GridItemHTMLElement, HistoryPanelState>();
    collectGridTree(this.root).forEach(g => {
      g.engine.nodes.forEach(n => {
        const el = n.el as GridItemHTMLElement | undefined;
        if (!el) return;
        map.set(el, {
          el,
          grid: g,
          x: n.x ?? 0,
          y: n.y ?? 0,
          w: n.w ?? 1,
          h: n.h ?? 1,
        });
      });
    });
    return map;
  }

  /**
   * Build the list of truly changed panels. Panels added/removed for real are out
   * of scope (the panel set is expected identical around a step); an element that
   * is only transferred via removeWidget(false)+reparent+makeWidget keeps the same
   * DOM identity and is diffed normally.
   */
  private _diff(
    before: Map<GridItemHTMLElement, HistoryPanelState>,
    after: Map<GridItemHTMLElement, HistoryPanelState>,
  ): PanelChange[] | null {
    // A genuine add/remove changes the panel set: this history does not cover it.
    for (const el of before.keys()) {
      if (!after.has(el)) return null;
    }
    const changes: PanelChange[] = [];
    after.forEach((a, el) => {
      const b = before.get(el);
      if (!b) return; // newly added panel - out of scope
      if (b.grid !== a.grid || !sameSnapshotPos(b, a.x, a.y, a.w, a.h)) {
        changes.push({ el, before: b, after: a });
      }
    });
    return changes;
  }

  private _commit(tx: Transaction): void {
    const after = this._capture();
    const changes = this._diff(tx.before, after);
    // Empty diff = no-op (e.g. moved and released back where it started): no step,
    // and redo stack is intentionally NOT cleared.
    if (!changes || changes.length === 0) return;
    const entry: HistoryEntry = { id: ++this._seq, changes };
    this._past.push(entry);
    if (this._past.length > this._maxSteps) this._past.shift();
    // A new valid operation invalidates the redo branch.
    this._future.length = 0;
  }

  // ---------------------------------------------------------------------------
  // replay with pre-flight validation (all-or-nothing)
  // ---------------------------------------------------------------------------

  private _replay(reason: LayoutHistoryReason): boolean {
    if (this._tx) return false; // run/gesture not finished
    const entry = reason === 'undo' ? this._past[this._past.length - 1] : this._future[this._future.length - 1];
    if (!entry) return false;

    const targetSide: 'before' | 'after' = reason === 'undo' ? 'before' : 'after';
    if (!this._validate(entry, targetSide)) return false;

    // Apply through GridStack so engine membership, node.grid, DOM parent,
    // position attributes/styles and container heights are reconciled together
    // without firing added/removed/change events.
    const states: HistoryPanelState[] = entry.changes.map(c => (targetSide === 'before' ? c.before : c.after));
    this.root._historyApply(states);

    if (reason === 'undo') {
      this._past.pop();
      this._future.push(entry);
    } else {
      this._future.pop();
      this._past.push(entry);
    }

    // One notification only, after every grid in the tree has been restored.
    const detail: LayoutHistoryChangeDetail = { reason, canUndo: this.canUndo, canRedo: this.canRedo };
    this.root.el.dispatchEvent(new CustomEvent<LayoutHistoryChangeDetail>('historychange', { detail }));
    return true;
  }

  /**
   * Read-only pre-flight check. Every recorded element must still be live and sit
   * at the state the replay moves away from, and every target rectangle must be
   * free of panels that belong to OTHER steps (later independent placements).
   * Returns false without touching the tree or the stacks.
   */
  private _validate(entry: HistoryEntry, targetSide: 'before' | 'after'): boolean {
    const grids = collectGridTree(this.root);
    const liveGrids = new Set<GridStack>(grids);
    const stepEls = new Set<GridItemHTMLElement>(entry.changes.map(c => c.el));

    for (const c of entry.changes) {
      const target = targetSide === 'before' ? c.before : c.after;
      const away = targetSide === 'before' ? c.after : c.before;

      const el = c.el;
      if (!el || !el.isConnected) return false;
      const node = el.gridstackNode as GridStackNode | undefined;
      if (!node || node.el !== el) return false;
      // The recorded panel must not have been independently moved/reparented since.
      if (node.grid !== away.grid) return false;
      if ((node.x ?? 0) !== away.x || (node.y ?? 0) !== away.y ||
        (node.w ?? 1) !== away.w || (node.h ?? 1) !== away.h) {
        return false;
      }
      // The grid we want to restore it into must still be part of the tree.
      if (!liveGrids.has(target.grid) || !target.grid.el?.isConnected) return false;
    }

    // No outside (later-placed / untouched) panel may occupy a restored rectangle.
    for (const c of entry.changes) {
      const target = targetSide === 'before' ? c.before : c.after;
      const rect = { x: target.x, y: target.y, w: target.w, h: target.h };
      for (const n of target.grid.engine.nodes) {
        if (n.el && stepEls.has(n.el)) continue; // all panels of this step move together
        if (Utils.isIntercepted(n, rect)) return false;
      }
    }
    return true;
  }
}
