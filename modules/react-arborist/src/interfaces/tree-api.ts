import { EditResult } from "../types/handlers.js";
import { BoolFunc, Identity, IdObj } from "../types/utils.js";
import { TreeProps } from "../types/tree-props.js";
import { MutableRefObject } from "react";
import { Align, FixedSizeList, ListOnItemsRenderedProps, VariableSizeList } from "react-window";
import * as utils from "../utils.js";
import { DefaultCursor } from "../components/default-cursor.js";
import { DefaultRow } from "../components/default-row.js";
import { DefaultNode } from "../components/default-node.js";
import { NodeApi } from "./node-api.js";
import { edit } from "../state/edit-slice.js";
import { Actions, RootState } from "../state/root-reducer.js";
import { focus, treeBlur } from "../state/focus-slice.js";
import { createRoot } from "../data/create-root.js";
import { ROOT_ID } from "../data/root-id.js";
import { actions as visibility } from "../state/open-slice.js";
import { actions as selection } from "../state/selection-slice.js";
import { actions as dnd } from "../state/dnd-slice.js";
import { DefaultDragPreview } from "../components/default-drag-preview.js";
import { DefaultContainer } from "../components/default-container.js";
import type { Cursor } from "../dnd/compute-drop.js";
import type { DropResult } from "../dnd/drop-hook.js";
import { createAnimationFrameThrottle } from "../dnd/animation-frame-throttle.js";
import { Store } from "redux";
import { createList } from "../data/create-list.js";
import { createIndex } from "../data/create-index.js";

const { safeRun } = utils;

/** The state kept while a `rangeSelection="session"` preview is open. The
 * anchor and endpoint are node ids, never row indices, so a data update can
 * reorder or rebuild the visible list without the range drifting. The
 * pre-entry selection is a snapshot of ids; deleted ids are filtered out
 * whenever it is restored, because a deleted node cannot come back from it. */
type RangeSessionState = {
  anchorId: string;
  endpointId: string;
  preSelection: Set<string>;
  preFocusId: string | null;
  preAnchor: string | null;
  preMostRecent: string | null;
};

function sameIds(a: Set<string>, b: Set<string>): boolean {
  if (a.size !== b.size) return false;
  for (const id of a) if (!b.has(id)) return false;
  return true;
}

export class TreeApi<T> {
  static editPromise: null | ((args: EditResult) => void);
  root: NodeApi<T>;
  visibleNodes: NodeApi<T>[];
  /** Number of nodes matching the current searchTerm (0 when not filtered).
   * Computed alongside visibleNodes so reading it never re-traverses the tree.
   * See the filteredCount getter for the consumer-facing contract. */
  private matchCount: number = 0;
  visibleStartIndex: number = 0;
  visibleStopIndex: number = 0;
  idToIndex: { [id: string]: number };
  /* Memoized prefix-sum of row heights; only used for variable heights. */
  private rowOffsets: number[] | null = null;
  /** The most recent hover, and the throttle that applies it to the store.
   * See hover() for why the two are separate. Shared by every drop target so
   * the last hover of a frame wins, whichever row produced it. */
  private pendingHover: { drop: DropResult | null; cursor: Cursor | null } | null = null;
  private hoverThrottle = createAnimationFrameThrottle();
  private scrollToken = 0;
  /** Type-to-find buffer. It resets 600ms after the last key and is cleared
   * when the tree unmounts, so the timer doesn't outlive the instance. */
  private typeaheadTerm = "";
  private typeaheadMatched = false;
  private typeaheadTimeout: ReturnType<typeof setTimeout> | null = null;
  /** The open `rangeSelection="session"` preview, if any. Kept per TreeApi so
   * two tree instances never share a session. */
  private rangeSession: RangeSessionState | null = null;
  /** A deferred structural refresh is queued (see scheduleRangeRefresh). */
  private rangeRefreshScheduled = false;
  /** The searchTerm changed while a session was open: the next refresh cancels
   * the session instead of recomputing it. */
  private rangeSearchCancelPending = false;

  constructor(
    public store: Store<RootState, Actions>,
    public props: TreeProps<T>,
    public list: MutableRefObject<FixedSizeList | VariableSizeList | null>,
    public listEl: MutableRefObject<HTMLDivElement | null>,
  ) {
    /* Changes here must also be made in update() */
    this.root = createRoot<T>(this);
    const { list: visibleNodes, matchCount } = createList<T>(this);
    this.visibleNodes = visibleNodes;
    this.matchCount = matchCount;
    this.idToIndex = createIndex(this.visibleNodes);
  }

  /* Changes here must also be made in constructor() */
  update(props: TreeProps<T>) {
    const prevSearchTerm = this.searchTerm;
    this.props = props;
    this.root = createRoot<T>(this);
    const { list: visibleNodes, matchCount } = createList<T>(this);
    this.visibleNodes = visibleNodes;
    this.matchCount = matchCount;
    this.idToIndex = createIndex(this.visibleNodes);
    this.rowOffsets = null;

    /* A session preview follows node identity, so a data/visibility change
       mid-preview has to be reconciled here. update() runs during render, so
       scheduleRangeRefresh defers the store write and any onSelect call to a
       microtask. Scheduling on every update (not only when the visible id list
       changes) matters for deletes that only touch a hidden row: the visible
       list is identical, but a pre-selected hidden id may have been removed. A
       searchTerm change is handled as a cancellation, applied after the new
       filtered list is in place. */
    if (this.rangeSession) {
      if (prevSearchTerm !== this.searchTerm) this.rangeSearchCancelPending = true;
      /* The mode was switched off mid-run: cancel it (like a mode-off search
         change) rather than leaving its extra rows committed. Deferred through
         the same microtask so no store write happens during render. */
      if (props.rangeSelection !== "session" || props.disableMultiSelection) {
        this.rangeSearchCancelPending = true;
      }
      this.scheduleRangeRefresh();
    }

    /* Variable-height mode renders a VariableSizeList, which caches item
       measurements by index and never invalidates them on its own. When the
       visible nodes change (insert/remove/reorder), those cached sizes belong
       to the wrong rows, so drop them. Fixed-height mode renders a
       FixedSizeList (no cache, nothing to reset). update() runs during render,
       so pass shouldForceUpdate=false: the in-progress render repaints the list
       and a forceUpdate here would warn about setting state mid-render. */
    const list = this.list.current;
    if (list && "resetAfterIndex" in list) {
      list.resetAfterIndex(0, false);
    }
  }

  /* Store helpers */

  dispatch(action: Actions) {
    return this.store.dispatch(action);
  }

  /** The internal redux state. Its shape is not part of the public API and can
   * change in any release; prefer the TreeApi getters (e.g. dragDestinationParent,
   * willReceiveDrop) over reading it directly.
   * @internal */
  get state() {
    return this.store.getState();
  }

  get openState() {
    return this.state.nodes.open.unfiltered;
  }

  /* Tree Props */

  get width() {
    return this.props.width ?? 300;
  }

  get height() {
    return this.props.height ?? 500;
  }

  get indent() {
    return this.props.indent ?? 24;
  }

  /**
   * The fixed row height. When a `rowHeight` function is supplied for variable
   * heights, this returns the default (24); use `rowHeightAt(index)` to get the
   * height of a specific row.
   */
  get rowHeight() {
    return typeof this.props.rowHeight === "number" ? this.props.rowHeight : 24;
  }

  /**
   * The height of the row at `index`, evaluating the `rowHeight` function if
   * given. Falls back to the default height for an out-of-range index so this
   * never feeds an invalid `0` to react-window's `itemSize`.
   */
  rowHeightAt = (index: number): number => {
    const rowHeight = this.props.rowHeight;
    if (typeof rowHeight === "function") {
      const node = this.at(index);
      return node ? rowHeight(node) : this.rowHeight;
    }
    return rowHeight ?? 24;
  };

  /** The pixel offset of the top of the row at `index` from the top of the list. */
  rowTopPosition = (index: number): number => {
    /* Fixed heights: O(1). */
    if (typeof this.props.rowHeight !== "function") {
      return index * this.rowHeight;
    }
    /* Variable heights: O(1) amortized via a memoized prefix sum. */
    const offsets = this.getRowOffsets();
    const clamped = Math.max(0, Math.min(index, offsets.length - 1));
    return offsets[clamped];
  };

  /**
   * Tell the underlying virtualized list to recompute row heights at and after
   * `index`. Call this if a `rowHeight` function's output changes for reasons
   * the tree can't observe (e.g. external state).
   */
  redrawList = (afterIndex: number = 0) => {
    this.rowOffsets = null;
    /* Only the VariableSizeList (function rowHeight) caches measurements; a
       FixedSizeList has constant heights and nothing to recompute. */
    const list = this.list.current;
    if (list && "resetAfterIndex" in list) {
      list.resetAfterIndex(Math.max(0, afterIndex));
    }
  };

  /** Lazily-built prefix sum where offsets[i] is the top of row i. */
  private getRowOffsets(): number[] {
    if (this.rowOffsets) return this.rowOffsets;
    const offsets: number[] = [0];
    for (let i = 0; i < this.visibleNodes.length; i++) {
      offsets.push(offsets[i] + this.rowHeightAt(i));
    }
    this.rowOffsets = offsets;
    return offsets;
  }

  get overscanCount() {
    return this.props.overscanCount ?? 1;
  }

  get searchTerm() {
    return (this.props.searchTerm || "").trim();
  }

  get matchFn() {
    const match =
      this.props.searchMatch ??
      ((node, term) => {
        /* Search a node's own fields only. Including the children array would
           make every ancestor of a match match too, inflating filteredCount and
           matching folders on nested keys like "id" (#112). Ancestors are still
           kept in the filtered list to preserve the tree's structure. */
        const children = this.accessChildren(node.data);
        const values = Object.values(node.data as { [k: string]: unknown }).filter(
          (value) => children === null || value !== children,
        );
        const string = JSON.stringify(values);
        return string.toLocaleLowerCase().includes(term.toLocaleLowerCase());
      });
    return (node: NodeApi<T>) => match(node, this.searchTerm);
  }

  accessChildren(data: T) {
    const get = this.props.childrenAccessor || "children";
    return utils.access<readonly T[] | undefined>(data, get) ?? null;
  }

  accessId(data: T) {
    const get = this.props.idAccessor || "id";
    const id = utils.access<string>(data, get);
    if (!id)
      throw new Error(
        "Data must contain an 'id' property or props.idAccessor must return a string",
      );
    return id;
  }

  /**
   * Resolve an identifier to a node id. Public methods accept an id string, a
   * NodeApi, or the raw row data; this is the one place that turns any of those
   * into the string id used internally. Raw data is run through the configured
   * `idAccessor` so a custom accessor (e.g. `uuid`) is honored everywhere, not
   * just where nodes were built. A NodeApi already carries its accessor-derived
   * `id`, so it is used directly rather than re-accessed (the accessor reads the
   * underlying data, which a NodeApi does not expose under that key). Unlike
   * `accessId`, an unresolved id comes back as `undefined` rather than throwing,
   * preserving the previous behavior of the `id`-only lookup.
   */
  identify(identity: string | IdObj | T): string {
    if (typeof identity === "string") return identity;
    if (identity instanceof NodeApi) return identity.id;
    const get = this.props.idAccessor || "id";
    return utils.access<string>(identity, get);
  }

  identifyNull(identity: Identity | T): string | null {
    if (identity === null || identity === undefined) return null;
    return this.identify(identity);
  }

  /* Node Access */

  get firstNode() {
    return this.visibleNodes[0] ?? null;
  }

  get lastNode() {
    return this.visibleNodes[this.visibleNodes.length - 1] ?? null;
  }

  get focusedNode() {
    return this.get(this.state.nodes.focus.id) ?? null;
  }

  get mostRecentNode() {
    return this.get(this.state.nodes.selection.mostRecent) ?? null;
  }

  get nextNode() {
    const index = this.indexOf(this.focusedNode);
    if (index === null) return null;
    else return this.at(index + 1);
  }

  get prevNode() {
    const index = this.indexOf(this.focusedNode);
    if (index === null) return null;
    else return this.at(index - 1);
  }

  get(id: string | null): NodeApi<T> | null {
    if (!id) return null;
    if (id in this.idToIndex) return this.visibleNodes[this.idToIndex[id]] || null;
    else return null;
  }

  at(index: number): NodeApi<T> | null {
    return this.visibleNodes[index] || null;
  }

  nodesBetween(startId: string | null, endId: string | null) {
    if (startId === null || endId === null) return [];
    const index1 = this.indexOf(startId) ?? 0;
    const index2 = this.indexOf(endId);
    if (index2 === null) return [];
    const start = Math.min(index1, index2);
    const end = Math.max(index1, index2);
    return this.visibleNodes.slice(start, end + 1);
  }

  indexOf(id: Identity | T) {
    const key = this.identifyNull(id);
    if (!key) return null;
    return this.idToIndex[key];
  }

  /* Data Operations */

  get editingId() {
    return this.state.nodes.edit.id;
  }

  createInternal() {
    return this.create({ type: "internal" });
  }

  createLeaf() {
    return this.create({ type: "leaf" });
  }

  async create(
    opts: {
      type?: "internal" | "leaf";
      parentId?: null | string;
      index?: null | number;
    } = {},
  ) {
    const parentId = opts.parentId === undefined ? utils.getInsertParentId(this) : opts.parentId;
    const index = opts.index ?? utils.getInsertIndex(this);
    const type = opts.type ?? "leaf";
    const data = await safeRun(this.props.onCreate, {
      type,
      parentId,
      index,
      parentNode: this.get(parentId),
    });
    if (data) {
      this.focus(data);
      setTimeout(() => {
        this.edit(data).then(() => {
          this.select(data);
          this.activate(data);
        });
      });
    }
  }

  async delete(node: Identity | T | (string | IdObj | T)[]) {
    if (!node) return;
    const idents = Array.isArray(node) ? node : [node];
    const ids = idents.map((i) => this.identify(i));
    const nodes = ids.map((id) => this.get(id)!).filter((n) => !!n);
    /* Reduce instead of spreading one argument per selected node, which
       overflows the call stack when a very large tree is select-all deleted. */
    const fromIndex = nodes.reduce(
      (min, n) => Math.min(min, n.rowIndex ?? 0),
      nodes[0]?.rowIndex ?? 0,
    );
    await safeRun(this.props.onDelete, { nodes, ids });
    this.redrawList(fromIndex);
  }

  edit(node: string | IdObj | T): Promise<EditResult> {
    const id = this.identify(node);
    this.resolveEdit({ cancelled: true });
    this.scrollQuietly(id);
    this.dispatch(edit(id));
    this.redrawList(this.get(id)?.rowIndex ?? 0);
    return new Promise((resolve) => {
      TreeApi.editPromise = resolve;
    });
  }

  async submit(identity: Identity | T, value: string) {
    if (!identity) return;
    const id = this.identify(identity);
    await safeRun(this.props.onRename, {
      id,
      name: value,
      node: this.get(id)!,
    });
    this.dispatch(edit(null));
    this.resolveEdit({ cancelled: false, value });
    this.redrawList(this.get(id)?.rowIndex ?? 0);
    setTimeout(() => this.onFocus()); // Return focus to element;
  }

  reset() {
    this.dispatch(edit(null));
    this.resolveEdit({ cancelled: true });
    this.redrawList();
    setTimeout(() => this.onFocus()); // Return focus to element;
  }

  activate(id: Identity | T) {
    const node = this.get(this.identifyNull(id));
    if (!node) return;
    safeRun(this.props.onActivate, node);
  }

  private resolveEdit(value: EditResult) {
    const resolve = TreeApi.editPromise;
    if (resolve) resolve(value);
    TreeApi.editPromise = null;
  }

  /* Focus and Selection */

  get selectedIds() {
    return this.state.nodes.selection.ids;
  }

  get selectedNodes() {
    let nodes = [];
    for (let id of Array.from(this.selectedIds)) {
      const node = this.get(id);
      if (node) nodes.push(node);
    }
    return nodes;
  }

  focus(node: Identity | T, opts: { scroll?: boolean } = {}) {
    if (!node) return;
    /* Focus is responsible for scrolling, while selection is
     * responsible for focus. If selectionFollowsFocus, then
     * just select it. */
    if (this.props.selectionFollowsFocus) {
      this.select(node);
    } else {
      this.commitRangeSelectionIfActive();
      this.dispatch(focus(this.identify(node)));
      if (opts.scroll !== false) this.scrollQuietly(node);
      if (this.focusedNode) safeRun(this.props.onFocus, this.focusedNode);
    }
  }

  pageUp() {
    const start = this.visibleStartIndex;
    const stop = this.visibleStopIndex;
    const page = stop - start;
    let index = this.focusedNode?.rowIndex ?? 0;
    if (index > start) {
      index = start;
    } else {
      index = Math.max(start - page, 0);
    }
    this.focus(this.at(index));
  }

  pageDown() {
    const start = this.visibleStartIndex;
    const stop = this.visibleStopIndex;
    const page = stop - start;
    let index = this.focusedNode?.rowIndex ?? 0;
    if (index < stop) {
      index = stop;
    } else {
      index = Math.min(index + page, this.visibleNodes.length - 1);
    }
    this.focus(this.at(index));
  }

  select(node: Identity | T, opts: { align?: Align; focus?: boolean } = {}) {
    if (!node) return;
    this.commitRangeSelectionIfActive();
    const changeFocus = opts.focus !== false;
    const id = this.identify(node);
    if (changeFocus) this.dispatch(focus(id));
    if (this.get(id)?.isSelectable) {
      this.setSelection({
        ids: [id],
        anchor: id,
        mostRecent: id,
      });
    }
    this.scrollQuietly(id, opts.align);
    if (this.focusedNode && changeFocus) {
      safeRun(this.props.onFocus, this.focusedNode);
    }
  }

  deselect(node: Identity | T) {
    if (!node) return;
    this.commitRangeSelectionIfActive();
    const id = this.identify(node);
    this.dispatch(selection.remove(id));
    safeRun(this.props.onSelect, this.selectedNodes);
  }

  selectMulti(identity: Identity | T, opts: { align?: Align; focus?: boolean } = {}) {
    const node = this.get(this.identifyNull(identity));
    if (!node) return;
    this.commitRangeSelectionIfActive();
    const changeFocus = opts.focus !== false;
    if (changeFocus) this.dispatch(focus(node.id));
    if (node.isSelectable) {
      this.dispatch(selection.add(node.id));
      this.dispatch(selection.anchor(node.id));
      this.dispatch(selection.mostRecent(node.id));
    }
    this.scrollQuietly(node, opts.align);
    if (this.focusedNode && changeFocus) {
      safeRun(this.props.onFocus, this.focusedNode);
    }
    safeRun(this.props.onSelect, this.selectedNodes);
  }

  selectContiguous(identity: Identity | T) {
    if (!identity) return;
    this.commitRangeSelectionIfActive();
    const id = this.identify(identity);
    this.dispatch(focus(id));
    if (this.get(id)?.isSelectable) {
      const { anchor, mostRecent } = this.state.nodes.selection;
      const selectableNodes = this.filterSelectableNodes(
        this.nodesBetween(anchor, this.identifyNull(id)),
      );
      this.dispatch(selection.remove(this.nodesBetween(anchor, mostRecent).map((n) => n.id)));
      this.dispatch(selection.add(selectableNodes.map((n) => n.id)));
      this.dispatch(selection.mostRecent(id));
    }
    this.scrollQuietly(id);
    if (this.focusedNode) safeRun(this.props.onFocus, this.focusedNode);
    safeRun(this.props.onSelect, this.selectedNodes);
  }

  deselectAll() {
    this.commitRangeSelectionIfActive();
    // setSelection fires onSelect; don't fire it again here (see #332).
    this.setSelection({ ids: [], anchor: null, mostRecent: null });
  }

  selectAll() {
    this.commitRangeSelectionIfActive();
    const allSelectableNodes = this.filterSelectableNodes(Object.keys(this.idToIndex));
    // setSelection fires onSelect; don't fire it again here (see #332).
    this.setSelection({
      ids: allSelectableNodes,
      anchor: allSelectableNodes[0] ?? null,
      mostRecent: allSelectableNodes[allSelectableNodes.length - 1] ?? null,
    });
    this.dispatch(focus(this.lastNode?.id));
    if (this.focusedNode) safeRun(this.props.onFocus, this.focusedNode);
  }

  private filterSelectableNodes(nodes: (IdObj | string)[]) {
    return nodes
      .map((n) => this.get(this.identify(n)))
      .filter((n): n is NodeApi<T> => !!n && n.isSelectable);
  }

  setSelection(args: {
    ids: (IdObj | string | T)[] | null;
    anchor: Identity | T;
    mostRecent: Identity | T;
  }) {
    this.commitRangeSelectionIfActive();
    const ids = new Set(args.ids?.map((i) => this.identify(i)));
    const anchor = this.identifyNull(args.anchor);
    const mostRecent = this.identifyNull(args.mostRecent);
    this.dispatch(selection.set({ ids, anchor, mostRecent }));
    safeRun(this.props.onSelect, this.selectedNodes);
  }

  /* Range Selection Sessions (rangeSelection="session") */

  /** True while a Shift+Arrow range preview is open. */
  get rangeSelectionActive() {
    return this.rangeSession !== null;
  }

  /** Commit a preview opened by rangeSelection="session" before running an
   * ordinary action (click, non-Shift navigation, or a public selection call).
   * Committing keeps the previewed selection, so the action starts from what
   * the user sees. A no-op when no session is open or the mode is off. */
  private commitRangeSelectionIfActive() {
    if (this.rangeSession) this.commitRangeSelection();
  }

  /**
   * Extend (or start) the Shift+Arrow preview toward `direction`. The first
   * call snapshots the current selection and focus, then moves the endpoint one
   * visible row away from the focused node. Later calls move the endpoint, and
   * the selection is always rebuilt from the snapshot plus the rows between the
   * anchor and endpoint, so reversing the direction drops only the rows this
   * run added.
   */
  extendRangeSelection(direction: "up" | "down") {
    if (this.props.disableMultiSelection || this.props.rangeSelection !== "session") return;
    if (!this.rangeSession) {
      const focused = this.focusedNode;
      const anchorId = focused?.id ?? (direction === "down" ? this.firstNode : this.lastNode)?.id;
      if (!anchorId) return; // Nothing visible to select; stay on the tree container.
      const { selection: stateSelection, focus: stateFocus } = this.state.nodes;
      this.rangeSession = {
        anchorId,
        endpointId: anchorId,
        preSelection: new Set(stateSelection.ids),
        preFocusId: stateFocus.id,
        preAnchor: stateSelection.anchor,
        preMostRecent: stateSelection.mostRecent,
      };
    }
    this.moveRangeSelection(direction);
  }

  private moveRangeSelection(direction: "up" | "down") {
    const session = this.rangeSession;
    if (!session) return;
    /* Move relative to the endpoint's projection: when the endpoint is hidden
       inside a collapsed folder, the nearest visible ancestor is what the user
       sees, and the next keypress should step from there. */
    const projected =
      this.projectVisible(session.endpointId) ?? this.projectVisible(session.anchorId);
    const index = projected
      ? this.idToIndex[projected.id]
      : direction === "down"
        ? -1
        : this.visibleNodes.length;
    const nextIndex = (index ?? -1) + (direction === "down" ? 1 : -1);
    const next = this.visibleNodes[nextIndex];
    if (!next) return; // At the end of the list; keep the current preview.
    session.endpointId = next.id;
    this.applyRangePreview();
    this.scrollQuietly(next.id);
  }

  /** Recompute and apply the preview from the session's saved state. Safe to
   * call after the data changes: it works from node identities and the current
   * visible list, never from row indices captured earlier. */
  private applyRangePreview() {
    const session = this.rangeSession;
    if (!session) return;
    /* A deleted anchor cannot anchor anything; cancel rather than revive it. */
    if (!this.findNode(session.anchorId)) {
      this.cancelRangeSelection({ keepTreeFocused: this.state.nodes.focus.treeFocused });
      return;
    }
    if (!this.findNode(session.endpointId)) {
      /* The endpoint is gone; fall back to the anchor. The deleted node is not
         resurrected because the next recompute starts from the anchor. */
      session.endpointId = session.anchorId;
    }

    const existing = this.existingIds();
    const ids = new Set<string>();
    /* Start from the pre-entry selection. Deleted ids fall out; hidden ids that
       still exist stay selected, so they survive the preview and the callback. */
    for (const id of session.preSelection) if (existing.has(id)) ids.add(id);

    const anchor = this.projectVisible(session.anchorId);
    const endpoint = this.projectVisible(session.endpointId);
    if (anchor && endpoint) {
      const a = this.idToIndex[anchor.id];
      const b = this.idToIndex[endpoint.id];
      const start = Math.min(a, b);
      const end = Math.max(a, b);
      for (let i = start; i <= end; i++) {
        const node = this.visibleNodes[i];
        if (node?.isSelectable) ids.add(node.id);
      }
    }

    const focusId = endpoint?.id ?? anchor?.id ?? null;
    const changed = !sameIds(this.state.nodes.selection.ids, ids);
    if (changed) {
      this.dispatch(
        selection.set({ ids, anchor: session.anchorId, mostRecent: session.endpointId }),
      );
    }
    this.applySessionFocus(focusId);
    if (changed) safeRun(this.props.onSelect, this.nodesForIds(ids));
  }

  private applySessionFocus(focusId: string | null) {
    const focusState = this.state.nodes.focus;
    /* Only an id change is a logical focus change. Comparing the id alone (not
       treeFocused) keeps a deferred refresh from re-dispatching on every pass
       when the tree is blurred, which would schedule another update forever. */
    if (focusState.id === focusId) return;
    this.setLogicalFocus(focusId, focusState.treeFocused);
    const node = focusId ? this.get(focusId) : null;
    if (node) safeRun(this.props.onFocus, node);
  }

  /** Commit a session preview: stop tracking it and keep the current selection
   * and focus. Any not-yet-flushed structural refresh is dropped. */
  commitRangeSelection() {
    if (!this.rangeSession) return;
    this.applyRangePreview(); // Make sure the store holds the final preview.
    this.endRangeSession();
  }

  /**
   * Cancel a session preview and restore the selection and logical focus saved
   * when it started, dropping ids that no longer exist. Focus restoration never
   * steals DOM focus: when `keepTreeFocused` is false the focus is restored
   * only in the store (the tree stays blurred), so focus stays where it is
   * outside the tree.
   */
  cancelRangeSelection(opts: { keepTreeFocused?: boolean } = {}) {
    const session = this.rangeSession;
    if (!session) return false;
    this.endRangeSession();

    const existing = this.existingIds();
    const ids = new Set<string>();
    for (const id of session.preSelection) if (existing.has(id)) ids.add(id);
    const anchor = session.preAnchor && existing.has(session.preAnchor) ? session.preAnchor : null;
    const mostRecent =
      session.preMostRecent && existing.has(session.preMostRecent) ? session.preMostRecent : null;
    const changed = !sameIds(this.state.nodes.selection.ids, ids);
    this.dispatch(selection.set({ ids, anchor, mostRecent }));

    const focusId = this.restoreFocusId(session.preFocusId);
    const keepTreeFocused =
      opts.keepTreeFocused ?? this.state.nodes.focus.treeFocused;
    this.setLogicalFocus(focusId, keepTreeFocused);
    if (changed) safeRun(this.props.onSelect, this.nodesForIds(ids));
    return true;
  }

  private endRangeSession() {
    this.rangeSession = null;
    this.rangeRefreshScheduled = false;
    this.rangeSearchCancelPending = false;
  }

  /** The focus to restore after a cancelled session: a surviving, visible node
   * for the old focus, its nearest visible ancestor when it was collapsed or
   * filtered away, or the first visible selectable node when it was deleted
   * (or had no visible ancestor left). */
  private restoreFocusId(preFocusId: string | null): string | null {
    if (!preFocusId) return null;
    const node = this.findNode(preFocusId);
    if (!node) return this.visibleNodes.find((n) => n.isSelectable)?.id ?? null;
    const visible = this.projectVisible(preFocusId);
    if (visible) return visible.id;
    /* Still in the data but hidden with no visible ancestor — the ordinary
       post-filter rule: land on the first visible selectable row. */
    return this.visibleNodes.find((n) => n.isSelectable)?.id ?? null;
  }

  /** Drop an open session without dispatching. Used when the tree unmounts,
   * where writing to the store would only schedule a render that never comes. */
  discardRangeSelection() {
    this.rangeSession = null;
    this.rangeRefreshScheduled = false;
    this.rangeSearchCancelPending = false;
  }

  /** Drive the store's logical focus. When the tree is not focused (or the
   * caller insists it stay blurred) the flag is cleared again right after, so
   * RowContainer's focus effect cannot pull DOM focus back from another
   * control. */
  private setLogicalFocus(id: string | null, keepTreeFocused: boolean) {
    this.dispatch(focus(id));
    if (!keepTreeFocused) this.dispatch(treeBlur());
  }

  /** The nearest visible node at or above `id`, or null when the node is not in
   * the tree / entirely under collapsed or filtered-away ancestors. */
  private projectVisible(id: string): NodeApi<T> | null {
    let node: NodeApi<T> | null = this.findNode(id);
    while (node) {
      if (node.id in this.idToIndex) return node;
      node = node.parent;
    }
    return null;
  }

  /** Look a node up by id anywhere in the tree, including rows hidden by a
   * collapsed folder or a search filter. `get()` only sees visible rows. */
  private findNode(id: string): NodeApi<T> | null {
    if (!id || id === ROOT_ID) return null;
    return utils.dfs(this.root, id);
  }

  private existingIds(): Set<string> {
    const ids = new Set<string>();
    utils.walk(this.root, (node) => {
      if (!node.isRoot) ids.add(node.id);
    });
    return ids;
  }

  /** NodeApi instances for every id, including hidden ones, so onSelect in
   * session mode reports the complete surviving selection. */
  private nodesForIds(ids: Set<string>): NodeApi<T>[] {
    const nodes: NodeApi<T>[] = [];
    for (const id of ids) {
      const node = this.findNode(id);
      if (node) nodes.push(node);
    }
    return nodes;
  }

  /** Apply an externally-controlled `selection` prop. External selection wins
   * over an open preview: the session is ended (without restoring) and the new
   * value is selected. */
  applyControlledSelection(selectionProp: string | undefined) {
    if (this.rangeSession) this.endRangeSession();
    if (selectionProp) this.select(selectionProp, { focus: false });
    else this.deselectAll();
  }

  /** Called from update() when data, the visible list, or a relevant prop
   * changed while a session is open. Recomputing is deferred to a microtask so
   * no business callback fires during React's render (update() runs in the
   * render path). */
  private scheduleRangeRefresh() {
    if (this.rangeRefreshScheduled) return;
    this.rangeRefreshScheduled = true;
    Promise.resolve().then(() => {
      if (!this.rangeRefreshScheduled) return; // ended or committed meanwhile
      this.rangeRefreshScheduled = false;
      if (!this.rangeSession) {
        this.rangeSearchCancelPending = false;
        return;
      }
      if (this.rangeSearchCancelPending) {
        this.rangeSearchCancelPending = false;
        this.cancelRangeSelection({
          keepTreeFocused: this.state.nodes.focus.treeFocused,
        });
        return;
      }
      this.applyRangePreview();
    });
  }

  /* Drag and Drop */

  get cursorParentId() {
    const { cursor } = this.state.dnd;
    switch (cursor.type) {
      case "highlight":
        return cursor.id;
      default:
        return null;
    }
  }

  get cursorOverFolder() {
    return this.state.dnd.cursor.type === "highlight";
  }

  get dragNodes() {
    return this.state.dnd.dragIds
      .map((id) => this.get(id))
      .filter((n): n is NodeApi<T> => n !== null);
  }

  get dragNode() {
    return this.get(this.state.nodes.drag.id);
  }

  get dragDestinationParent() {
    return this.get(this.state.dnd.destinationParentId);
  }

  get dragDestinationIndex() {
    return this.state.dnd.destinationIndex;
  }

  /** The target of the last hover, whether or not it has been applied to the
   * store yet. */
  private get hoverTarget(): DropResult {
    const pending = this.pendingHover?.drop;
    if (pending) return pending;
    const { parentId, index } = this.state.dnd;
    return { parentId, index };
  }

  canDrop() {
    if (this.isFiltered) return false;
    const parentNode = this.get(this.hoverTarget.parentId) ?? this.root;
    const dragNodes = this.dragNodes;
    const isDisabled = this.props.disableDrop;

    for (const drag of dragNodes) {
      if (!drag) return false;
      if (!parentNode) return false;
      if (drag.isInternal && utils.isDescendant(parentNode, drag)) return false;
    }

    // Allow the user to insert their own logic
    if (typeof isDisabled == "function") {
      return !isDisabled({
        parentNode,
        dragNodes: this.dragNodes,
        index: this.hoverTarget.index || 0,
      });
    } else if (typeof isDisabled == "string") {
      // @ts-ignore
      return !parentNode.data[isDisabled];
    } else if (typeof isDisabled === "boolean") {
      return !isDisabled;
    } else {
      return true;
    }
  }

  /* Called by the drop hooks on every hover. Records the computed target for
     the drop guard (canDrop() and drop() read hoverTarget), then — only when
     that target is actually droppable — surfaces it to consumers
     (willReceiveDrop, dragDestinationParent) and shows the cursor. When it
     isn't droppable, the consumer-facing destination and the cursor are both
     cleared so they never disagree with canDrop() (#247); the guard still sees
     the real target, so releasing over an invalid spot is rejected rather than
     falling back to a root drop. */
  hover(drop: DropResult | null, cursor: Cursor | null) {
    /* dragover fires many times per frame, and applying every one of them
       re-renders the tree faster than the browser paints, which is what makes
       the drag preview lag behind the pointer. Only the last hover of each
       frame reaches the store. The target itself is recorded synchronously:
       canDrop() and drop() have to see the spot the user actually released
       on, not the one the last painted frame left behind. */
    this.pendingHover = { drop, cursor };
    this.hoverThrottle.schedule(() => this.applyHover());
  }

  private applyHover() {
    const pending = this.pendingHover;
    this.pendingHover = null;
    /* A drag that ends before the frame arrives is handled by cancelHover(). */
    if (!pending) return;
    const { drop, cursor } = pending;
    if (drop) this.dispatch(dnd.hovering(drop.parentId, drop.index));
    if (drop && this.canDrop()) {
      this.dispatch(dnd.setDestination(drop.parentId, drop.index));
      if (cursor) this.showCursor(cursor);
    } else {
      this.dispatch(dnd.setDestination(null, null));
      this.hideCursor();
    }
  }

  /* Discard the hover waiting for the next frame. Called when the drag ends
     and when the tree unmounts. */
  cancelHover() {
    this.hoverThrottle.cancel();
    this.pendingHover = null;
  }

  /* Reset every piece of hover state together: the pending frame, the target
     canDrop() reads, the consumer-facing destination and the cursor. The drag
     handlers used to reset these one by one from outside, which let a folder
     stay highlighted via willReceiveDrop after the pointer left the tree. */
  clearHover() {
    this.cancelHover();
    this.dispatch(dnd.hovering(null, null));
    this.dispatch(dnd.setDestination(null, null));
    this.hideCursor();
  }

  /** True while a matching type-to-find term is accumulating. */
  get isSearching() {
    return this.typeaheadTerm !== "" && this.typeaheadMatched;
  }

  /** Append a character to the type-to-find term and focus the first visible
   * node whose name starts with it. A term expires 600ms after the last key. */
  typeahead(key: string) {
    if (this.typeaheadTimeout) clearTimeout(this.typeaheadTimeout);
    this.typeaheadTerm += key.toLowerCase();
    this.typeaheadTimeout = setTimeout(() => {
      this.typeaheadTerm = "";
      this.typeaheadMatched = false;
      this.typeaheadTimeout = null;
    }, 600);

    const term = this.typeaheadTerm;
    const node = this.visibleNodes.find((n) => {
      const data = n.data;
      return (
        data &&
        typeof data === "object" &&
        "name" in data &&
        typeof data.name === "string" &&
        data.name.toLowerCase().startsWith(term)
      );
    });

    this.typeaheadMatched = Boolean(node);
    if (node) this.focus(node.id);
  }

  clearTypeahead() {
    if (this.typeaheadTimeout) clearTimeout(this.typeaheadTimeout);
    this.typeaheadTimeout = null;
    this.typeaheadTerm = "";
    this.typeaheadMatched = false;
  }

  drop() {
    /* The release lands in the same task as the hover before it, a frame before
       that hover would reach the store. Apply it now so onMove — and anything it
       reads through dragDestinationParent / willReceiveDrop — sees the spot the
       user dropped on. The target is read first so it can't depend on what
       applyHover() chooses to dispatch. */
    const { parentId, index } = this.hoverTarget;
    this.applyHover();
    const { dragIds } = this.state.dnd;
    safeRun(this.props.onMove, {
      dragIds,
      parentId: parentId === ROOT_ID ? null : parentId,
      index: index === null ? 0 : index, // When it's null it was dropped over a folder
      dragNodes: this.dragNodes,
      parentNode: this.get(parentId),
    });
    this.open(parentId);
  }

  hideCursor() {
    this.dispatch(dnd.cursor({ type: "none" }));
  }

  showCursor(cursor: Cursor) {
    this.dispatch(dnd.cursor(cursor));
  }

  /* Visibility */

  open(identity: Identity | T, redraw: boolean = true) {
    const id = this.identifyNull(identity);
    if (!id) return;
    if (this.isOpen(id)) return;
    this.dispatch(visibility.open(id, this.isFiltered));
    if (redraw) this.redrawList(this.get(id)?.rowIndex ?? 0);
    safeRun(this.props.onToggle, id);
  }

  close(identity: Identity | T, redraw: boolean = true) {
    const id = this.identifyNull(identity);
    if (!id) return;
    if (!this.isOpen(id)) return;
    this.dispatch(visibility.close(id, this.isFiltered));
    if (redraw) this.redrawList(this.get(id)?.rowIndex ?? 0);
    safeRun(this.props.onToggle, id);
  }

  toggle(identity: Identity | T) {
    const id = this.identifyNull(identity);
    if (!id) return;
    return this.isOpen(id) ? this.close(id) : this.open(id);
  }

  openParents(identity: Identity | T) {
    const id = this.identifyNull(identity);
    if (!id) return;
    const node = utils.dfs(this.root, id);
    let parent = node?.parent;

    while (parent) {
      this.open(parent.id, false);
      parent = parent.parent;
    }
    this.redrawList();
  }

  openSiblings(node: NodeApi<T>) {
    const parent = node.parent;
    if (!parent) {
      this.toggle(node.id);
    } else if (parent.children) {
      const isOpen = node.isOpen;
      for (let sibling of parent.children) {
        if (sibling.isInternal) {
          if (isOpen) this.close(sibling.id, false);
          else this.open(sibling.id, false);
        }
      }
      this.redrawList();
      this.scrollQuietly(this.focusedNode);
    }
  }

  openAll() {
    utils.walk(this.root, (node) => {
      if (node.isInternal) this.open(node.id, false);
    });
    this.redrawList();
  }

  closeAll() {
    utils.walk(this.root, (node) => {
      if (node.isInternal) this.close(node.id, false);
    });
    this.redrawList();
  }

  /* Scrolling */

  scrollTo(identity: Identity | T, align: Align = "smart") {
    if (!identity) return Promise.resolve();
    const token = ++this.scrollToken;
    return this.scrollWhenReady(this.identify(identity), align, () => token !== this.scrollToken);
  }

  /* For scrolls that are a side effect of focus, selection or editing. Nobody
     awaits them, so a rejection would surface as an unhandled one. They also
     leave the token alone, so a controlled selection update can't cancel a
     pending scrollTo(). */
  private scrollQuietly(identity: Identity | T, align: Align = "smart") {
    if (!identity) return;
    this.scrollWhenReady(this.identify(identity), align, () => false).catch(() => {});
  }

  private scrollWhenReady(id: string, align: Align, superseded: () => boolean) {
    this.openParents(id);
    return utils
      .waitFor(() => superseded() || id in this.idToIndex)
      .then(
        () => {
          if (superseded()) return;
          const index = this.idToIndex[id];
          if (index === undefined) return;
          this.list.current?.scrollToItem(index, align);
          /* react-window only scrolls vertically. A deeply nested node is
             indented by level * indent and can sit past the right edge when rows
             overflow horizontally, so bring it into view ourselves (#220). */
          this.scrollToNodeHorizontally(this.get(id));
        },
        // Only waitFor giving up is ignored; errors thrown while scrolling reject.
        () => {},
      );
  }

  /**
   * Horizontally scroll the list so the node's indented content is in view.
   * A no-op when the list doesn't overflow horizontally (the common case), so
   * it never disturbs scrolling for trees that fit their width.
   */
  private scrollToNodeHorizontally(node: NodeApi<T> | null) {
    const el = this.listEl.current;
    if (!node || !el) return;
    const maxScroll = el.scrollWidth - el.clientWidth;
    if (maxScroll <= 0) return; // nothing to scroll
    const left = node.level * this.indent;
    const viewLeft = el.scrollLeft;
    const viewRight = el.scrollLeft + el.clientWidth;
    /* The visible range is half-open [viewLeft, viewRight): a pixel at viewRight
       is already clipped. Only move when the node's indentation falls outside
       it, aligning its content start to the left edge so the label is revealed,
       clamped to the list's scrollable range. */
    if (left < viewLeft || left >= viewRight) {
      el.scrollLeft = Math.max(0, Math.min(left, maxScroll));
    }
  }

  /**
   * Scroll the list vertically to an exact pixel offset from the top. This is
   * the offset-based counterpart to scrollTo(), handy for saving and restoring
   * a scroll position (#194). Negative values are clamped to the top; react-
   * window clamps the upper bound to the scrollable range.
   */
  scrollToOffset(offset: number) {
    /* Coerce non-finite offsets (NaN/Infinity, easy to get from malformed
       persisted state) to the top rather than forwarding them to the list. */
    const safe = Number.isFinite(offset) ? Math.max(0, offset) : 0;
    this.list.current?.scrollTo(safe);
  }

  /** The list's current vertical scroll offset, in pixels from the top. */
  get scrollOffset(): number {
    return this.listEl.current?.scrollTop ?? 0;
  }

  /* State Checks */

  get isEditing() {
    return this.state.nodes.edit.id !== null;
  }

  get isFiltered() {
    return !!this.props.searchTerm?.trim();
  }

  /** The number of nodes matching the current search term, counted across the
   * whole tree regardless of which folders are open. Returns 0 when there is no
   * active search. Consumers use this to render match counts or a "no results"
   * message (#112, #256). Ancestors shown only to keep the tree's structure
   * intact are not counted. The count is computed once when the visible list is
   * built (see createList), so reading it never re-traverses the tree. */
  get filteredCount() {
    return this.matchCount;
  }

  get hasFocus() {
    return this.state.nodes.focus.treeFocused;
  }

  get hasNoSelection() {
    return this.state.nodes.selection.ids.size === 0;
  }

  get hasOneSelection() {
    return this.state.nodes.selection.ids.size === 1;
  }

  get hasMultipleSelections() {
    return this.state.nodes.selection.ids.size > 1;
  }

  isSelected(id?: string) {
    if (!id) return false;
    return this.state.nodes.selection.ids.has(id);
  }

  isOpen(id?: string) {
    if (!id) return false;
    if (id === ROOT_ID) return true;
    const def = this.props.openByDefault ?? true;
    if (this.isFiltered) {
      return this.state.nodes.open.filtered[id] ?? true; // Filtered folders are always opened by default
    } else {
      return this.state.nodes.open.unfiltered[id] ?? def;
    }
  }

  isEditable(data: T) {
    return this.isActionPossible(data, this.props.disableEdit);
  }

  isDraggable(data: T) {
    return this.isActionPossible(data, this.props.disableDrag);
  }

  isSelectable(data: T) {
    return this.isActionPossible(data, this.props.disableSelect);
  }

  private isActionPossible(data: T, disabler: string | boolean | BoolFunc<T> = () => false) {
    return !utils.access(data, disabler);
  }

  isDragging(node: Identity | T) {
    const id = this.identifyNull(node);
    if (!id) return false;
    return this.state.nodes.drag.id === id;
  }

  isFocused(id: string) {
    return this.hasFocus && this.state.nodes.focus.id === id;
  }

  isMatch(node: NodeApi<T>) {
    return this.matchFn(node);
  }

  willReceiveDrop(node: Identity | T) {
    const id = this.identifyNull(node);
    if (!id) return false;
    const { destinationParentId, destinationIndex } = this.state.dnd;
    return id === destinationParentId && destinationIndex === null;
  }

  /* Tree Event Handlers */

  onFocus() {
    const node = this.focusedNode || this.firstNode;
    if (node) this.dispatch(focus(node.id));
  }

  onBlur() {
    this.dispatch(treeBlur());
    /* A Shift+Arrow preview is cancelled when focus leaves the whole tree. It
       restores logical focus only: keepTreeFocused stays false, so RowContainer
       never pulls DOM focus back from the control that just received it. */
    this.cancelRangeSelection({ keepTreeFocused: false });
  }

  onItemsRendered(args: ListOnItemsRenderedProps) {
    this.visibleStartIndex = args.visibleStartIndex;
    this.visibleStopIndex = args.visibleStopIndex;
  }

  /* Get Renderers */

  get renderContainer() {
    return this.props.renderContainer || DefaultContainer;
  }

  get renderRow() {
    return this.props.renderRow || DefaultRow;
  }

  get renderNode() {
    return this.props.children || DefaultNode;
  }

  get renderDragPreview() {
    return this.props.renderDragPreview || DefaultDragPreview;
  }

  get renderCursor() {
    return this.props.renderCursor || DefaultCursor;
  }
}
