// Copyright (c) Jupyter Development Team.
// Distributed under the terms of the Modified BSD License.
/*-----------------------------------------------------------------------------
| Copyright (c) 2014-2017, PhosphorJS Contributors
|
| Distributed under the terms of the BSD 3-Clause License.
|
| The full license is in the file LICENSE, distributed with this software.
|----------------------------------------------------------------------------*/
import { ElementExt } from '@lumino/domutils';

import { MessageLoop } from '@lumino/messaging';

import { Signal } from '@lumino/signaling';

import { SplitPanel } from './splitpanel';

import { Widget } from './widget';

import type { SplitLayout } from './splitlayout';

/**
 * A measured axis of a two-child {@link SplitPanel}, expressed in the
 * shared client coordinate space.
 *
 * #### Notes
 *
 * `origin` is the client coordinate of the panel content start (the outer
 * leading edge of the first child). It is derived from the real bounding
 * rect plus the computed border and padding, so panels living in different
 * containers with different offsets share one coordinate system instead of
 * comparing their `offsetLeft`/`offsetTop` values.
 *
 * `available` is the length distributed to the two child outer boxes after
 * the real spacing is removed (`firstSize + spacing + secondSize` equals
 * the panel content length).
 *
 * The min/max values are the outer-box constraints read the same way
 * `LayoutItem.fit` reads them (`ElementExt.sizeLimits` on the child nodes).
 * CSS transforms are intentionally not part of these layout measurements.
 */
export interface SplitHandleAxisMeasure {
  /** Whether the panel lays out along the horizontal axis. */
  readonly horizontal: boolean;

  /** Client coordinate of the content start edge along the axis. */
  readonly origin: number;

  /** Length available to the two child outer sizes along the axis. */
  readonly available: number;

  /** Current client coordinate of the separator handle leading edge. */
  readonly handleClient: number;

  /** Minimum outer size of the first child along the axis. */
  readonly firstMin: number;

  /** Maximum outer size of the first child along the axis. */
  readonly firstMax: number;

  /** Minimum outer size of the second child along the axis. */
  readonly secondMin: number;

  /** Maximum outer size of the second child along the axis. */
  readonly secondMax: number;
}

/**
 * A closed interval in the shared client coordinate space.
 */
export interface SplitHandleInterval {
  /** The lower feasible separator coordinate. */
  readonly min: number;

  /** The upper feasible separator coordinate. */
  readonly max: number;
}

/**
 * Compute the feasible separator interval for one two-child split panel.
 *
 * Given the shared separator coordinate `p` (the client X of a horizontal
 * handle's left boundary or the client Y of a vertical handle's top
 * boundary) and the first child outer size `s0`, `p = origin + s0`. The
 * fixed track satisfies `s0 + s1 = available`, so both children's min/max
 * constraints translate directly into bounds on `p`.
 *
 * This is a pure function so the clamping contract can be exercised
 * without a DOM; the group supplies values measured from the real layout.
 */
export function computeSplitHandleInterval(
  measure: SplitHandleAxisMeasure
): SplitHandleInterval {
  const {
    origin,
    available,
    firstMin,
    firstMax,
    secondMin,
    secondMax
  } = measure;

  // s0 >= firstMin and s1 = available - s0 <= secondMax.
  const min = Math.max(origin + firstMin, origin + available - secondMax);

  // s0 <= firstMax and s1 = available - s0 >= secondMin.
  const max = Math.min(origin + firstMax, origin + available - secondMin);

  return { min, max };
}

/**
 * Intersect a list of feasible intervals.
 *
 * @returns The common interval, or `null` when the ranges do not overlap.
 */
export function intersectSplitHandleIntervals(
  intervals: ReadonlyArray<SplitHandleInterval>
): SplitHandleInterval | null {
  let min = -Infinity;
  let max = Infinity;
  for (const interval of intervals) {
    min = Math.max(min, interval.min);
    max = Math.min(max, interval.max);
  }
  return min <= max ? { min, max } : null;
}

/**
 * A group which shares one vertical or horizontal separator guide across
 * several two-child {@link SplitPanel}s.
 *
 * All members must use the same orientation. Horizontal groups align the
 * left boundary of every separator handle on one client X; vertical groups
 * align the top boundary on one client Y. Every commit measures all active
 * members fresh, intersects their real feasible ranges, clamps the request
 * to that single common interval once, and submits the same client
 * position to every member through the real `SplitLayout`.
 */
export class SplitHandleGroup {
  /**
   * Construct a new linked split handle group.
   */
  constructor() {
    this._changed = new Signal<this, number>(this);
  }

  /**
   * A signal emitted after a commit which actually changed the shared
   * separator position or a collapse state.
   *
   * The payload is the committed client-space separator coordinate. Slots
   * are invoked synchronously after every member has completed its layout
   * pass. Failed requests and repeated unchanged requests do not emit.
   */
  get changed(): Signal<this, number> {
    return this._changed;
  }

  /**
   * Whether the group has been disposed.
   */
  get isDisposed(): boolean {
    return this._disposed;
  }

  /**
   * The last committed shared separator client coordinate, or `null` before
   * the first successful commit / when the group is empty.
   *
   * The position is retained when all members are collapsed or removed so a
   * later restore or drag continues from the saved guide line.
   */
  get position(): number | null {
    return this._position;
  }

  /**
   * The current common feasible interval over the active (not collapsed)
   * members, measured from the live DOM on every access.
   *
   * @returns The common bounds, or `null` when there are no active members
   *   or their feasible ranges do not intersect.
   */
  get commonBounds(): SplitHandleInterval | null {
    const active = this._activeMembers();
    if (active.length === 0) {
      return null;
    }
    const solved = this._solve(active);
    return solved ? { min: solved.min, max: solved.max } : null;
  }

  /**
   * Add a split panel as a member of the group.
   *
   * The panel must be attached, have exactly two child widgets which are
   * both visible, use the group orientation (the first member establishes
   * it), and not already belong to another group. Violations throw a
   * `TypeError`.
   *
   * After validation the common feasible range is computed. If no common
   * position exists, the panel is not attached to the group and neither the
   * existing members nor the new panel are modified; `false` is returned.
   * On success the group clamps its current separator line (the new panel's
   * own current separator for the first member) into the new common range
   * and aligns every member to the resulting client position.
   *
   * @returns `true` when the panel joined and the group committed, `false`
   *   when no common feasible position exists.
   */
  add(panel: SplitPanel): boolean {
    if (this._disposed) {
      throw new TypeError('SplitHandleGroup cannot add to a disposed group.');
    }

    // Adding the same panel twice to this group is an idempotent no-op.
    const existing = this._findMember(panel);
    if (existing) {
      return true;
    }

    if (!(panel instanceof SplitPanel)) {
      throw new TypeError(
        'SplitHandleGroup.add expects a SplitPanel instance.'
      );
    }
    if (!panel.isAttached || !panel.node.isConnected) {
      throw new TypeError(
        'SplitHandleGroup.add requires an attached SplitPanel.'
      );
    }
    if (panel.widgets.length !== 2) {
      throw new TypeError(
        'SplitHandleGroup supports SplitPanels with exactly two child widgets.'
      );
    }
    if (panel.widgets.some(widget => widget.isHidden)) {
      throw new TypeError(
        'SplitHandleGroup.add requires both child widgets to be visible.'
      );
    }
    if (this._orientation !== null && panel.orientation !== this._orientation) {
      throw new TypeError(
        'SplitHandleGroup members must share the same orientation.'
      );
    }
    if (panel._groupLink !== null && panel._groupLink !== this) {
      throw new TypeError(
        'SplitPanel already belongs to another SplitHandleGroup.'
      );
    }

    const member: Member = { panel, collapsed: null };
    this._members.push(member);

    // Measure and intersect before installing any link or writing geometry,
    // so an infeasible addition leaves both sides untouched.
    const solved = this._solve(this._members);
    if (!solved) {
      this._members.splice(this._members.length - 1, 1);
      return false;
    }

    const isFirst = this._members.length === 1;
    const request =
      isFirst || this._position === null
        ? solved.measures.get(panel)!.handleClient
        : this._position;
    const position = clamp(request, solved.min, solved.max);

    // Install the drag link and disposal observation only after the
    // membership is confirmed feasible.
    panel._groupLink = this;
    panel.disposed.connect(this._onPanelDisposed);

    this._orientation = panel.orientation;
    const changed = this._commit(this._members, position);
    if (changed) {
      this._emit(position);
    }
    return true;
  }

  /**
   * Remove a panel from the group.
   *
   * Any pending animation frame or active group drag on the panel is
   * cancelled, the drag link is unbound, and the panel returns to ordinary
   * independent dragging. Geometry already committed and any collapse
   * state on the panel are preserved. Removing the last member clears the
   * group orientation but retains the last separator position.
   */
  remove(panel: SplitPanel): void {
    const index = this._members.findIndex(member => member.panel === panel);
    if (index === -1) {
      return;
    }
    const member = this._members[index];

    // Cancel a queued drag frame / grab before unbinding so a late frame
    // cannot write the departing panel through the group path.
    panel._cancelLinkedDrag();
    panel._groupLink = null;
    panel.disposed.disconnect(this._onPanelDisposed);

    this._members.splice(index, 1);
    if (this._dragPanel === panel) {
      this._dragPanel = null;
    }
    if (this._members.length === 0) {
      this._orientation = null;
    }
  }

  /**
   * Request a shared separator client position.
   *
   * Every active member's real min/max constraints, available length and
   * client origin are re-measured first and converted into handle
   * intervals; the intervals are intersected and the finite request is
   * clamped once to the common range. All active members then submit the
   * same position in one synchronous layout round.
   *
   * @param clientPosition - The desired separator coordinate in client
   *   pixels (X for horizontal groups, Y for vertical). Must be finite.
   *
   * @returns `true` when a common feasible range existed and the request was
   *   submitted; `false` when there are no active members or the current
   *   constraints have no common intersection.
   */
  moveTo(clientPosition: number): boolean {
    if (typeof clientPosition !== 'number' || !Number.isFinite(clientPosition)) {
      throw new TypeError(
        'SplitHandleGroup.moveTo requires a finite numeric client position.'
      );
    }
    if (this._disposed) {
      return false;
    }

    const active = this._activeMembers();
    if (active.length === 0) {
      // No active member: keep the last saved separator position.
      return false;
    }

    const solved = this._solve(active);
    if (!solved) {
      // Empty intersection: skip this submission entirely; no partial update.
      return false;
    }

    const position = clamp(clientPosition, solved.min, solved.max);
    const changed = this._commit(active, position);
    if (changed) {
      this._emit(position);
    }
    return true;
  }

  /**
   * Collapse or restore one member's first or second child.
   *
   * Collapsing hides the child through the real `Widget.hide()` path
   * (preserving the widget object and its internal state); the member leaves
   * the common interval and its remaining child is arranged by the real
   * `SplitLayout`. Repeating the same collapse state is a no-op.
   *
   * Restoring re-includes the member in the feasibility solve using the
   * current group separator line as the request. Only when a common feasible
   * range exists is the child shown and the whole group re-aligned. If no
   * intersection exists the panel stays collapsed and every displayed
   * member's geometry and size hints remain untouched; `false` is returned.
   *
   * @param panel - A member of the group.
   * @param side - Which child to collapse (`'first'` or `'second'`), or
   *   `null` to restore a collapsed member.
   *
   * @returns `true` when the requested state is in effect (including an
   *   unchanged repeated request), `false` when the panel is not a member or
   *   a restore has no common feasible range.
   */
  setCollapsed(panel: SplitPanel, side: SplitHandleGroup.Side): boolean {
    if (side !== null && side !== 'first' && side !== 'second') {
      throw new TypeError(
        'SplitHandleGroup.setCollapsed side must be "first", "second", or null.'
      );
    }
    if (this._disposed) {
      return false;
    }

    const member = this._findMember(panel);
    if (!member) {
      return false;
    }

    // Repeated identical state produces no change and no signal.
    if (member.collapsed === side) {
      return true;
    }

    if (side === null) {
      return this._restore(member);
    }

    const targetIndex = side === 'first' ? 0 : 1;

    // Switching directly between collapse sides: bring the previously
    // hidden child back first so the layout transitions through a valid
    // two-child state before the new child is hidden.
    if (member.collapsed !== null) {
      const oldIndex = member.collapsed === 'first' ? 0 : 1;
      panel.widgets[oldIndex].show();
    }

    panel.widgets[targetIndex].hide();

    // Deliver the posted fit/update messages so the real SplitLayout has
    // already re-arranged the surviving child before the signal is read.
    MessageLoop.flush();

    member.collapsed = side;

    // The remaining active members were already committed at the saved
    // group line, which stays feasible after a member leaves the set.
    if (this._position !== null) {
      this._emit(this._position);
    }
    return true;
  }

  /**
   * Dispose the group: detach every member link, cancel drag frames and
   * clear signal connections. Committed geometry and collapse states on
   * the panels are left as they are.
   */
  dispose(): void {
    if (this._disposed) {
      return;
    }
    this._disposed = true;
    for (const member of [...this._members]) {
      this.remove(member.panel);
    }
    this._dragPanel = null;
    Signal.clearData(this);
  }

  /**
   * `SplitPanel.IGroupDragLink.groupAcceptDrag`.
   *
   * Only the shared separator (handle index `0`) of an active member starts
   * a group drag. The grab offset itself stays inside `SplitPanel`; the
   * frame callback reports the resulting handle client coordinate.
   */
  groupAcceptDrag(panel: SplitPanel, handleIndex: number): boolean {
    if (this._disposed) {
      return false;
    }
    const member = this._findMember(panel);
    if (!member || member.collapsed !== null || handleIndex !== 0) {
      return false;
    }
    this._dragPanel = panel;
    return true;
  }

  /**
   * `SplitPanel.IGroupDragLink.groupDragTo`.
   */
  groupDragTo(panel: SplitPanel, clientPosition: number): void {
    if (this._disposed || this._dragPanel !== panel) {
      return;
    }
    if (!this._findMember(panel)) {
      return;
    }
    this.moveTo(clientPosition);
  }

  /**
   * `SplitPanel.IGroupDragLink.groupDragFinish`.
   */
  groupDragFinish(panel: SplitPanel): void {
    if (this._dragPanel === panel) {
      this._dragPanel = null;
    }
  }

  /**
   * `SplitPanel.IGroupDragLink.groupChildRemoved`.
   *
   * A child removed from a member invalidates the two-child contract, so the
   * panel is unlinked. Its committed geometry is preserved.
   */
  groupChildRemoved(panel: SplitPanel): void {
    this.remove(panel);
  }

  /**
   * Restore a collapsed member after a fresh common-feasibility solve.
   *
   * The child stays hidden (and no layout/signal mutation occurs) until the
   * intersection is known to be non-empty.
   */
  private _restore(member: Member): boolean {
    const panel = member.panel;

    // The solve set is the currently active members plus the restoring
    // member. Other collapsed members remain excluded.
    const solveSet = this._members.filter(
      candidate => candidate.collapsed === null || candidate === member
    );
    const solved = this._solve(solveSet);
    if (!solved) {
      // No common domain: keep the panel collapsed and leave every
      // displayed member's sizes and size hints untouched.
      return false;
    }

    const request =
      this._position ?? solved.measures.get(panel)?.handleClient ?? 0;
    const position = clamp(request, solved.min, solved.max);

    // Feasible: reveal the child and let the real SplitLayout re-fit with
    // both children before the group submits the shared position.
    const hiddenIndex = member.collapsed === 'first' ? 0 : 1;
    panel.widgets[hiddenIndex].show();
    MessageLoop.flush();

    member.collapsed = null;
    this._commit(solveSet, position);
    this._emit(position);
    return true;
  }

  /**
   * Return the members whose two children are currently active.
   */
  private _activeMembers(): Member[] {
    return this._members.filter(member => member.collapsed === null);
  }

  /**
   * Find the group record for a panel.
   */
  private _findMember(panel: SplitPanel): Member | null {
    return this._members.find(member => member.panel === panel) ?? null;
  }

  /**
   * Measure every member and intersect its handle interval.
   */
  private _solve(
    members: ReadonlyArray<Member>
  ): (SplitHandleInterval & { measures: Map<SplitPanel, SplitHandleAxisMeasure> }) | null {
    const intervals: SplitHandleInterval[] = [];
    const measures = new Map<SplitPanel, SplitHandleAxisMeasure>();
    for (const member of members) {
      const measure = this._measure(member.panel);
      if (!measure) {
        return null;
      }
      measures.set(member.panel, measure);
      intervals.push(computeSplitHandleInterval(measure));
    }
    const common = intersectSplitHandleIntervals(intervals);
    if (!common) {
      return null;
    }
    return { min: common.min, max: common.max, measures };
  }

  /**
   * Read the real axis geometry and constraints of one panel.
   */
  private _measure(panel: SplitPanel): SplitHandleAxisMeasure | null {
    const layout = panel.layout as SplitLayout | null;
    if (!layout || panel.widgets.length !== 2 || layout.handles.length < 1) {
      return null;
    }

    const horizontal = layout.orientation === 'horizontal';
    const node = panel.node;
    const panelRect = node.getBoundingClientRect();
    const box = ElementExt.boxSizing(node);

    const handle = layout.handles[0];
    const handleRect = handle.getBoundingClientRect();

    const firstLimits = ElementExt.sizeLimits(panel.widgets[0].node);
    const secondLimits = ElementExt.sizeLimits(panel.widgets[1].node);

    const startBorder = horizontal ? box.borderLeft : box.borderTop;
    const startPadding = horizontal ? box.paddingLeft : box.paddingTop;
    const boxSum = horizontal ? box.horizontalSum : box.verticalSum;
    const offsetSize = horizontal ? node.offsetWidth : node.offsetHeight;
    const panelStart = horizontal ? panelRect.left : panelRect.top;

    // Content start in client coordinates: border-box origin plus the
    // real leading border and padding. No CSS transform is read here; the
    // client rect anchors the shared coordinate while constraints stay in
    // layout pixels.
    const origin = panelStart + startBorder + startPadding;

    // The SplitLayout reserves one spacing track between two visible
    // children (`_fixed = spacing` for the two-item case).
    const available = Math.max(0, offsetSize - boxSum - layout.spacing);
    const handleClient = horizontal ? handleRect.left : handleRect.top;

    return {
      horizontal,
      origin,
      available,
      handleClient,
      firstMin: horizontal ? firstLimits.minWidth : firstLimits.minHeight,
      firstMax: horizontal ? firstLimits.maxWidth : firstLimits.maxHeight,
      secondMin: horizontal ? secondLimits.minWidth : secondLimits.minHeight,
      secondMax: horizontal ? secondLimits.maxWidth : secondLimits.maxHeight
    };
  }

  /**
   * Submit one common client position to every member in a single pass.
   *
   * Each panel is adjusted through the production `SplitLayout.adjustHandle`
   * half of the drag path and then given a synchronous resize message, so
   * the real layout writes the widget/handle geometry and sends resize
   * messages before this method returns. The shared coordinate is converted
   * to the panel's own offset coordinate only by anchoring on the real
   * handle `offsetLeft`/`offsetTop` and applying the measured client delta;
   * offset coordinates from different containers are never compared.
   *
   * @returns `true` when at least one handle's real client boundary moved.
   */
  private _commit(members: ReadonlyArray<Member>, position: number): boolean {
    let changed = false;

    for (const member of members) {
      const panel = member.panel;
      const before = this._measure(panel);
      if (!before) {
        continue;
      }

      this._applyPosition(panel, position);

      const layout = panel.layout as SplitLayout;
      const afterRect = layout.handles[0].getBoundingClientRect();
      const afterClient = before.horizontal ? afterRect.left : afterRect.top;
      if (Math.abs(afterClient - before.handleClient) > 1e-6) {
        changed = true;
      }
    }

    this._position = position;
    return changed;
  }

  /**
   * Move one panel's separator so its handle leading edge sits at the
   * shared client position.
   */
  private _applyPosition(panel: SplitPanel, position: number): void {
    const layout = panel.layout as SplitLayout;
    const horizontal = layout.orientation === 'horizontal';
    const handle = layout.handles[0];

    const handleRect = handle.getBoundingClientRect();
    const currentClient = horizontal ? handleRect.left : handleRect.top;
    const clientDelta = position - currentClient;

    // Anchor in the panel's own offset coordinate and express the movement
    // as the measured client delta. `adjustHandle` recomputes the delta
    // from `handle.offsetLeft`/`offsetTop`, so passing the anchored target
    // makes its internal movement exactly `clientDelta`.
    const offsetAnchor = horizontal ? handle.offsetLeft : handle.offsetTop;
    layout.adjustHandle(0, offsetAnchor + clientDelta);

    // Run the real layout pass synchronously with the panel's measured
    // border-box size, matching SplitPanel's per-frame apply path.
    MessageLoop.sendMessage(
      panel,
      new Widget.ResizeMessage(panel.node.offsetWidth, panel.node.offsetHeight)
    );
  }

  /**
   * Emit the changed signal with the committed position.
   */
  private _emit(position: number): void {
    this._changed.emit(position);
  }

  /**
   * Disposal slot for a member panel's `disposed` signal.
   */
  private _onPanelDisposed = (panel: SplitPanel): void => {
    this.remove(panel);
  };

  private _members: Member[] = [];
  private _orientation: SplitLayout.Orientation | null = null;
  private _position: number | null = null;
  private _dragPanel: SplitPanel | null = null;
  private _disposed = false;
  private readonly _changed: Signal<this, number>;
}

/**
 * The namespace for the `SplitHandleGroup` class statics.
 */
export namespace SplitHandleGroup {
  /**
   * The side of a two-child panel which is collapsed, or `null` when both
   * children are active.
   */
  export type Side = 'first' | 'second' | null;

  /**
   * A feasible interval in client coordinates.
   */
  export interface IBounds extends SplitHandleInterval {}
}

/**
 * A group member record.
 */
interface Member {
  /** The member panel. */
  readonly panel: SplitPanel;

  /** The currently collapsed side, or `null` when both children visible. */
  collapsed: SplitHandleGroup.Side;
}

/**
 * Clamp a value to an inclusive interval.
 */
function clamp(value: number, min: number, max: number): number {
  return Math.min(Math.max(value, min), max);
}
