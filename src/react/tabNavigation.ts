import type { Key } from "react";

/**
 * @internal
 */
export interface TabNavigationDeps {
  /** The element whose direct children are the row elements. */
  getContainer(): HTMLElement | null;
  /** The element representing the list itself, used to keep the focus in it. */
  getListContainer(): HTMLElement | null;
  getCount(): number;
  /** Get the React key of the row at the given index in the latest order. */
  getKey(index: number): Key;
  getEnabled(): boolean;
  getIsRowEnabled(): (index: number) => boolean;
  /** Re-render to mount or unmount the extra kept rows. */
  requestRender(): void;
  scrollToIndex(index: number): void;
}

interface RowInfo {
  key: Key;
  index: number;
}

interface PendingHandoff {
  originKey: Key;
  originIndex: number;
  /** Accumulated logical steps from the origin row. Sign is the direction. */
  steps: number;
  /** Keys of rows that turned out to have no focusable control. */
  emptyKeys: Set<Key>;
  targetKey: Key | undefined;
  targetIndex: number | undefined;
}

// A subset of the HTML spec's focusable area that this feature supports:
// normal controls in the same document with `tabindex` of 0 or the default.
// Elements with a positive/negative tabindex, shadow roots, and nested
// virtual lists are out of scope.
const FOCUSABLE_SELECTOR = [
  "input:not([type=hidden])",
  "select",
  "textarea",
  "button",
  "a[href]",
  "area[href]",
  "iframe",
  "audio[controls]",
  "video[controls]",
  "[contenteditable]:not([contenteditable='false'])",
  "[tabindex]",
].join(",");

const isFocusable = (el: Element): el is HTMLElement => {
  const tabIndex = el.getAttribute("tabindex");
  if (tabIndex != null) {
    const value = Number(tabIndex);
    // Only `0` or the default are in scope.
    if (value !== 0) {
      return false;
    }
  }
  if (
    (el as HTMLInputElement).disabled ||
    // A control in a disabled fieldset is not focusable either.
    el.closest("fieldset:disabled") ||
    el.closest("[hidden]") ||
    el.closest("[inert]") ||
    el.getAttribute("aria-hidden") === "true"
  ) {
    return false;
  }
  return true;
};

const getControls = (row: HTMLElement): HTMLElement[] => {
  const controls: HTMLElement[] = [];
  for (const el of row.querySelectorAll(FOCUSABLE_SELECTOR)) {
    // The selector is a rough filter; the precise check rejects the out of
    // scope and the non-focusable ones.
    if (isFocusable(el)) {
      controls.push(el);
    }
  }
  return controls;
};

/**
 * @internal
 */
export interface TabNavigationController {
  /** Indexes of the extra rows that have to be kept mounted. */
  $getKeepIndexes(): number[];
  $onRowMount(el: HTMLElement, key: Key, index: number): void;
  $onRowUnmount(el: HTMLElement): void;
  $onItemsChange(): void;
  $onEnabledChange(): void;
  $observe(): void;
  $dispose(): void;
}

/**
 * @internal
 */
export const createTabNavigationController = (
  deps: TabNavigationDeps,
): TabNavigationController => {
  // DOM node -> row information, updated whenever the index of a row changes.
  const rows = new Map<HTMLElement, RowInfo>();
  // Latest key -> DOM node. A row is tracked by its React key, so reordering
  // and prepending never keep the wrong row mounted for a stale index.
  const keyToRows = new Map<Key, RowInfo & { el: HTMLElement }>();
  // Cached index hints to avoid scanning the logical order unnecessarily.
  const indexHints = new Map<Key, number>();

  let currentFocusKey: Key | null = null;
  let currentFocusIndex = 0;
  // Whether focus was last known to be inside the list. Used to fall back to
  // the list container when the focused row disappears: removing a focused
  // DOM node makes activeElement the body before the deletion can be observed.
  let lastFocusInList = false;

  let pending: PendingHandoff | null = null;
  // Extra row to keep mounted for the latest pending handoff target.
  let pendingKeepKey: Key | null = null;

  let observerDoc: Document | null = null;
  // The list container whose tabindex was added by us, if any.
  let tabindexAddedTo: HTMLElement | null = null;

  const isEnabled = () => deps.getEnabled();

  const getActiveElement = () =>
    deps.getContainer()?.ownerDocument.defaultView?.document.activeElement;

  const getListRoot = () => deps.getListContainer() ?? deps.getContainer();

  const isNodeInList = (node: Node | null | undefined): boolean => {
    const root = getListRoot();
    return !!(node && root && root.contains(node));
  };

  const isFocusInList = () =>
    !!getActiveElement() && isNodeInList(getActiveElement());

  // When the focused row is removed, activeElement is already the body by
  // the time a layout callback runs. Keep the intent to stay in the list
  // from the last focus state in that case.
  const shouldKeepFocusInList = (): boolean => {
    if (isFocusInList()) {
      return true;
    }
    const active = getActiveElement();
    return lastFocusInList && (!active || active === active.ownerDocument.body);
  };

  const getRowAt = (target: EventTarget | null): HTMLElement | null => {
    const container = deps.getContainer();
    if (
      !container ||
      !target ||
      !(target instanceof Node) ||
      !container.contains(target)
    ) {
      return null;
    }
    let el: HTMLElement | null =
      target instanceof Element ? (target as HTMLElement) : null;
    while (el && el !== container && el.parentElement !== container) {
      el = el.parentElement;
    }
    return el && el !== container ? el : null;
  };

  const getRowInfo = (row: HTMLElement): RowInfo | null => {
    const registered = rows.get(row);
    if (registered) {
      return registered;
    }
    // Fallback for an unexpected wrapper: derive the position from the DOM
    // order, which matches the ascending logical order.
    const container = deps.getContainer();
    if (container) {
      const index = Array.prototype.indexOf.call(
        container.children,
        row,
      ) as number;
      if (index >= 0 && index < deps.getCount()) {
        return { key: deps.getKey(index), index };
      }
    }
    return null;
  };

  const findIndexByKey = (key: Key, hint?: number): number | undefined => {
    const count = deps.getCount();
    if (!count) {
      return undefined;
    }
    const check = (index: number): number | undefined => {
      if (index >= 0 && index < count && deps.getKey(index) === key) {
        indexHints.set(key, index);
        return index;
      }
      return undefined;
    };
    const cached = indexHints.get(key);
    if (cached != null) {
      const found = check(cached);
      if (found != undefined) {
        return found;
      }
    }
    if (hint != undefined) {
      const found = check(hint);
      if (found != undefined) {
        return found;
      }
      // Items are usually shifted by prepending, so the row stays close.
      for (let distance = 1; distance < count; distance++) {
        const found = check(hint + distance) ?? check(hint - distance);
        if (found != undefined) {
          return found;
        }
      }
    } else {
      for (let index = 0; index < count; index++) {
        if (deps.getKey(index) === key) {
          indexHints.set(key, index);
          return index;
        }
      }
    }
    return undefined;
  };

  const focusListContainer = () => {
    const root = getListRoot();
    if (!root) {
      return;
    }
    if (!root.hasAttribute("tabindex")) {
      // Make the list container programmatically focusable without adding it
      // to the tab order, so the focus can stay in the list when the focused
      // row disappears.
      root.setAttribute("tabindex", "-1");
      tabindexAddedTo = root;
    }
    root.focus({ preventScroll: true });
  };

  const releaseCurrentFocus = () => {
    if (currentFocusKey != null) {
      currentFocusKey = null;
      // The extra keep may have been the reason the row was rendered.
      deps.requestRender();
    }
  };

  const invalidatePending = () => {
    if (!pending) {
      return;
    }
    pending = null;
    if (pendingKeepKey != null) {
      pendingKeepKey = null;
      deps.requestRender();
    }
  };
  const cancelPending = invalidatePending;

  // Move the focus out of the list to the nearest normal tabbable element
  // before/after it in document order. Used only at the edges of the list, so
  // that rows without controls or disabled rows at the edge do not trap the
  // focus.
  const exitList = (direction: 1 | -1): boolean => {
    const root = getListRoot();
    if (!root) {
      return false;
    }
    const doc = root.ownerDocument;
    let found: HTMLElement | null = null;
    for (const el of doc.querySelectorAll(FOCUSABLE_SELECTOR)) {
      // Skip everything inside the list.
      if (!isFocusable(el) || root.contains(el)) {
        continue;
      }
      if (direction > 0) {
        if (
          root.compareDocumentPosition(el) & Node.DOCUMENT_POSITION_FOLLOWING
        ) {
          found = el;
          break; // querySelectorAll is in document order
        }
      } else if (
        root.compareDocumentPosition(el) & Node.DOCUMENT_POSITION_PRECEDING
      ) {
        found = el;
      }
    }
    if (found) {
      found.focus();
      return true;
    }
    return false;
  };

  const isRowEnabled = (index: number) => deps.getIsRowEnabled()(index);

  // Find the row `steps` logical rows away from the origin in the latest
  // order, skipping disabled rows and rows known to have no focusable
  // control. Returns null if there is no such row.
  const findCandidate = (
    originIndex: number,
    steps: number,
    emptyKeys: Set<Key>,
  ): number | null => {
    const count = deps.getCount();
    const direction = steps > 0 ? 1 : -1;
    let remaining = Math.abs(steps);
    for (
      let index = originIndex + direction;
      index >= 0 && index < count;
      index += direction
    ) {
      if (!isRowEnabled(index)) {
        continue;
      }
      const key = deps.getKey(index);
      if (emptyKeys.has(key)) {
        continue;
      }
      const mounted = keyToRows.get(key);
      if (mounted && !getControls(mounted.el).length) {
        // It actually has no focusable control, so continue searching.
        emptyKeys.add(key);
        continue;
      }
      if (--remaining === 0) {
        return index;
      }
    }
    return null;
  };

  const setPendingTarget = (index: number): boolean => {
    if (!pending) {
      return false;
    }
    const key = deps.getKey(index);
    if (pending.targetKey === key && pending.targetIndex === index) {
      return false;
    }
    pending.targetKey = key;
    pending.targetIndex = index;
    if (pendingKeepKey !== key) {
      pendingKeepKey = key;
      // Mount the newly targeted row and unmount the previous target.
      deps.requestRender();
    }
    return true;
  };

  // The completion is deferred to a microtask: a burst of Tab presses in the
  // same task accumulates into one logical target instead of focusing the
  // rows passed through, and a target that mounts after a scroll is picked
  // up by a later microtask.
  let pumpQueued = false;

  // Try to hand the focus to the pending target. The row may have already
  // been mounted, or it may mount after the scroll caused by this handoff.
  const pumpNow = () => {
    let guard = 0;
    while (pending && guard++ < 100) {
      const key = pending.targetKey;
      const index = pending.targetIndex;
      if (key == undefined || index == undefined) {
        return;
      }
      const mounted = keyToRows.get(key);
      if (!mounted) {
        // Wait until the row actually mounts.
        return;
      }
      const controls = getControls(mounted.el);
      if (!controls.length) {
        // The target turned out to have no focusable control.
        pending.emptyKeys.add(key);
        pending.targetKey = undefined;
        pending.targetIndex = undefined;
        if (!recomputePending(true)) {
          return;
        }
        continue;
      }
      const target =
        pending.steps > 0 ? controls[0]! : controls[controls.length - 1]!;
      // Move the focus first. A row that has just been mounted may still be
      // hidden (unmeasured) and not focusable yet; in that case keep the
      // handoff pending and retry when the row is measured and rendered.
      target.focus({ preventScroll: true });
      const active = getActiveElement();
      if (active !== target && !(active && mounted.el.contains(active))) {
        // The row is mounted but still hidden (unmeasured), so `focus()` did
        // not move the focus. Keep the handoff pending; the next measurement
        // or render retries it (`$onItemsChange` / `$onRowMount`). Do not
        // self-schedule here, or a permanently hidden row would starve the
        // microtask queue.
        return;
      }
      currentFocusKey = key;
      currentFocusIndex = index;
      lastFocusInList = true;
      // Clear the handoff before the following renders, so the completion
      // keeps the completed target as the current focus row.
      pending = null;
      pendingKeepKey = null;
      deps.requestRender();
      return;
    }
  };

  // Run the pump immediately unless there is nothing pending, in which case
  // skip it so that a pending-invalidating race cannot be re-triggered.
  const pump = () => {
    if (pending) {
      pumpNow();
    }
  };

  // The completion is deferred to a microtask: a burst of Tab presses in the
  // same task accumulates into one logical target instead of focusing the
  // rows passed through, and a target that mounts after a scroll is picked
  // up by a later microtask.
  const schedulePump = () => {
    if (pumpQueued) {
      return;
    }
    pumpQueued = true;
    queueMicrotask(() => {
      pumpQueued = false;
      pump();
    });
  };

  const handleOriginGone = () => {
    // The starting row of this handoff has been removed. Cancel the handoff,
    // and keep the focus inside the list if it was there.
    if (shouldKeepFocusInList()) {
      lastFocusInList = true;
      focusListContainer();
    } else {
      lastFocusInList = false;
    }
    pending = null;
    if (pendingKeepKey != null) {
      pendingKeepKey = null;
    }
    currentFocusKey = null;
    deps.requestRender();
  };

  // Recompute the pending target from the handoff origin with the accumulated
  // step count in the latest order. Returns false if the handoff ended.
  const recomputePending = (allowExit: boolean): boolean => {
    if (!pending) {
      return false;
    }
    const originIndex = findIndexByKey(pending.originKey, pending.originIndex);
    if (originIndex === undefined) {
      handleOriginGone();
      return false;
    }
    pending.originIndex = originIndex;
    // The origin may have moved; the accumulated steps are from it.
    const targetIndex = findCandidate(
      originIndex,
      pending.steps,
      pending.emptyKeys,
    );
    if (targetIndex === null) {
      // No available row in this direction.
      const direction = pending.steps > 0 ? 1 : -1;
      pending = null;
      pendingKeepKey = null;
      deps.requestRender();
      if (allowExit) {
        // The user kept tabbing past the edge of the list. Never trap the
        // focus in it.
        return exitList(direction);
      }
      return false;
    }
    const changed = setPendingTarget(targetIndex);
    // A target change needs a fresh scroll. When the same target is kept for
    // an accumulated step, its earlier scroll is still valid and issuing
    // another equal `scrollTo` would only queue redundant work.
    if (changed) {
      deps.scrollToIndex(targetIndex);
    }
    return true;
  };

  const startHandoff = (
    originKey: Key,
    originIndex: number,
    steps: number,
  ): boolean => {
    const emptyKeys = new Set<Key>();
    const targetIndex = findCandidate(originIndex, steps, emptyKeys);
    if (targetIndex === null) {
      // No next/previous available row: leave the list naturally.
      return exitList(steps > 0 ? 1 : -1);
    }
    const targetKey = deps.getKey(targetIndex);
    pending = {
      originKey,
      originIndex,
      steps,
      emptyKeys,
      targetKey,
      targetIndex,
    };
    pendingKeepKey = targetKey;
    // Mount the target even if it is outside the rendered range.
    deps.requestRender();
    deps.scrollToIndex(targetIndex);
    // Do not try to focus before the scroll has been applied: a mounted but
    // not-yet-measured row may be hidden, and `focus()` would not move the
    // focus to it. The mount callback of the target pumps it afterwards.
    return true;
  };

  const onKeyDown = (ev: KeyboardEvent) => {
    if (!isEnabled() || ev.defaultPrevented) {
      return;
    }
    if (ev.key === "Escape") {
      // An explicit cancellation. The pending target must not take the
      // focus from the user later on.
      cancelPending();
      return;
    }
    if (ev.key !== "Tab") {
      return;
    }
    const container = deps.getContainer();
    if (!container || !container.contains(ev.target as Node)) {
      return;
    }
    const direction = ev.shiftKey ? -1 : 1;

    if (pending) {
      // Continue accumulating the logical target without focusing the rows
      // passed through.
      const nextSteps = pending.steps + direction;
      if (nextSteps === 0) {
        // The handoff is reversed back to the origin; swallow this Tab so the
        // focus does not land in a control before the origin's control.
        ev.preventDefault();
        cancelPending();
        return;
      }
      ev.preventDefault();
      pending.steps = nextSteps;
      // Recompute from the origin with the new count; the previous target
      // (kept mounted for the handoff) is released or replaced here.
      if (recomputePending(true)) {
        schedulePump();
      }
      return;
    }

    const row = getRowAt(ev.target);
    const rowInfo = row && getRowInfo(row);
    if (!rowInfo) {
      // The focus is on the list container itself: let the browser move it.
      return;
    }
    const controls = getControls(row);
    const currentIndex = controls.indexOf(ev.target as HTMLElement);
    if (currentIndex < 0) {
      // The focused element is not one of the row's focusable controls (for
      // example it is a descendant of a contenteditable).
      return;
    }
    if (
      (direction > 0 && currentIndex < controls.length - 1) ||
      (direction < 0 && currentIndex > 0)
    ) {
      // There is still a focusable control in this row in that direction,
      // so keep the browser's normal behavior.
      return;
    }
    if (startHandoff(rowInfo.key, rowInfo.index, direction)) {
      ev.preventDefault();
    }
  };

  const onPointerDown = () => {
    // Any click, including one outside the list, invalidates the handoff.
    cancelPending();
  };

  const onUserScroll = () => {
    // A wheel or a touch starts an explicit scroll by the user.
    cancelPending();
  };

  const onFocusIn = (ev: FocusEvent) => {
    if (!isEnabled()) {
      return;
    }
    const row = getRowAt(ev.target);
    if (!row) {
      if (isNodeInList(ev.target as Node)) {
        // The list container itself got the focus.
        lastFocusInList = true;
        releaseCurrentFocus();
      }
      return;
    }
    const rowInfo = getRowInfo(row);
    if (!rowInfo) {
      return;
    }
    lastFocusInList = true;
    currentFocusKey = rowInfo.key;
    currentFocusIndex = rowInfo.index;
    if (pending && pending.targetKey !== rowInfo.key) {
      // The focus moved somewhere else before the handoff completed. The
      // stale target must not take it back.
      pending = null;
      if (pendingKeepKey != null) {
        pendingKeepKey = null;
      }
      deps.requestRender();
    }
  };

  const onFocusOut = (ev: FocusEvent) => {
    if (!isEnabled()) {
      return;
    }
    const next = ev.relatedTarget as Node | null;
    if (!next) {
      // This may be caused by React removing the focused row, or by the user
      // moving the focus to a non-focusable target such as the body. Defer
      // the decision so the deletion can be resolved against the latest rows.
      queueMicrotask(() => {
        const active = getActiveElement();
        if (!isNodeInList(active)) {
          lastFocusInList = false;
          cancelPending();
          releaseCurrentFocus();
        }
      });
      return;
    }
    if (!isNodeInList(next)) {
      lastFocusInList = false;
      cancelPending();
      releaseCurrentFocus();
    }
  };

  return {
    $getKeepIndexes() {
      if (!isEnabled()) {
        return [];
      }
      const indexes: number[] = [];
      if (currentFocusKey != null) {
        const index = findIndexByKey(currentFocusKey, currentFocusIndex);
        if (index != undefined) {
          indexes.push(index);
        }
      }
      if (pending && pending.targetKey != undefined) {
        const index = findIndexByKey(pending.targetKey, pending.targetIndex);
        if (index != undefined && !indexes.includes(index)) {
          indexes.push(index);
        }
      }
      return indexes;
    },
    $onRowMount(el, key, index) {
      rows.set(el, { key, index });
      keyToRows.set(key, { key, index, el });
      indexHints.set(key, index);
      if (currentFocusKey === key) {
        currentFocusIndex = index;
      }
      if (pending) {
        schedulePump();
      }
    },
    $onRowUnmount(el) {
      const info = rows.get(el);
      rows.delete(el);
      if (info && keyToRows.get(info.key)?.el === el) {
        keyToRows.delete(info.key);
      }
    },
    $onItemsChange() {
      if (!isEnabled()) {
        if (currentFocusKey != null || pending != null) {
          // The config was turned off; release the extras.
          currentFocusKey = null;
          pending = null;
          pendingKeepKey = null;
          lastFocusInList = false;
          deps.requestRender();
        }
        return;
      }
      if (pending) {
        if (
          findIndexByKey(pending.originKey, pending.originIndex) === undefined
        ) {
          handleOriginGone();
          return;
        }
        // The target may have been removed or moved. Recompute it from the
        // origin with the accumulated steps in the latest order.
        if (recomputePending(false)) {
          schedulePump();
        }
        return;
      }
      if (currentFocusKey != null) {
        const index = findIndexByKey(currentFocusKey, currentFocusIndex);
        if (index === undefined) {
          const active = getActiveElement();
          if (active && isNodeInList(active)) {
            // The focus survived on another row, so just follow it.
            const row = getRowAt(active);
            const rowInfo = row && getRowInfo(row);
            if (rowInfo) {
              currentFocusKey = rowInfo.key;
              currentFocusIndex = rowInfo.index;
            } else {
              currentFocusKey = null;
            }
          } else if (shouldKeepFocusInList()) {
            focusListContainer();
            currentFocusKey = null;
            lastFocusInList = true;
          } else {
            currentFocusKey = null;
          }
          deps.requestRender();
        } else if (index !== currentFocusIndex) {
          // The row moved but has not been unmounted.
          currentFocusIndex = index;
          deps.requestRender();
        }
      } else if (lastFocusInList && deps.getCount() === 0) {
        // The list became empty while the focus was in it.
        if (shouldKeepFocusInList()) {
          focusListContainer();
          lastFocusInList = true;
        }
      }
    },
    $onEnabledChange() {
      if (!isEnabled()) {
        if (currentFocusKey != null || pending != null) {
          currentFocusKey = null;
          pending = null;
          pendingKeepKey = null;
          lastFocusInList = false;
          deps.requestRender();
        }
      }
    },
    $observe() {
      const doc = deps.getContainer()?.ownerDocument;
      if (!doc) {
        return;
      }
      observerDoc = doc;
      doc.addEventListener("keydown", onKeyDown, true);
      doc.addEventListener("pointerdown", onPointerDown, true);
      doc.addEventListener("wheel", onUserScroll, {
        capture: true,
        passive: true,
      });
      doc.addEventListener("touchstart", onUserScroll, {
        capture: true,
        passive: true,
      });
      doc.addEventListener("touchmove", onUserScroll, {
        capture: true,
        passive: true,
      });
      doc.addEventListener("focusin", onFocusIn);
      doc.addEventListener("focusout", onFocusOut);
    },
    $dispose() {
      const doc = observerDoc;
      if (doc) {
        doc.removeEventListener("keydown", onKeyDown, true);
        doc.removeEventListener("pointerdown", onPointerDown, true);
        doc.removeEventListener("wheel", onUserScroll, true);
        doc.removeEventListener("touchstart", onUserScroll, true);
        doc.removeEventListener("touchmove", onUserScroll, true);
        doc.removeEventListener("focusin", onFocusIn);
        doc.removeEventListener("focusout", onFocusOut);
      }
      observerDoc = null;
      if (tabindexAddedTo) {
        tabindexAddedTo.removeAttribute("tabindex");
        tabindexAddedTo = null;
      }
      rows.clear();
      keyToRows.clear();
      indexHints.clear();
      pending = null;
      pendingKeepKey = null;
      currentFocusKey = null;
      lastFocusInList = false;
    },
  };
};

