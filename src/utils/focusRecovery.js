import {
  HoverActionTypes,
  menuClass,
  menuContainerClass,
  menuItemClass,
  noScrollFocus
} from './constants';
import { indexOfNode } from './utils';

let levelSequence = 0;

const menuItemSelectorClass = `${menuClass}__${menuItemClass}`;

const getActiveElement = () => {
  if (typeof document === 'undefined') return null;
  return document.activeElement || null;
};

/**
 * An entry is a valid recovery candidate after the update only if its DOM node
 * is still mounted and it is not marked as disabled.
 */
export const isRecoveryEntryAvailable = (entry) =>
  !!entry && entry.isConnected && entry.getAttribute('aria-disabled') !== 'true';

/**
 * Select the next focused entry according to the sibling order *before* the
 * update. Entries that were inserted by the update are not part of `oldOrder`,
 * so they can never jump the queue.
 *
 * 1. First look at old entries that came after the previously focused entry.
 * 2. If none is available, look backwards at earlier old entries.
 * 3. If nothing is available, return `null` and the caller keeps focus on the
 *    menu container.
 */
export const selectNearestRecoveryEntry = (
  oldOrder,
  focusedEntry,
  isAvailable = isRecoveryEntryAvailable
) => {
  const focusedIndex = oldOrder.indexOf(focusedEntry);

  if (focusedIndex !== -1) {
    for (let i = focusedIndex + 1; i < oldOrder.length; i++) {
      if (isAvailable(oldOrder[i])) return oldOrder[i];
    }
    for (let i = focusedIndex - 1; i >= 0; i--) {
      if (isAvailable(oldOrder[i])) return oldOrder[i];
    }
    return null;
  }

  // The focused entry is not part of the snapshot (defensive fallback):
  // pick the first available old entry.
  for (const entry of oldOrder) {
    if (isAvailable(entry)) return entry;
  }
  return null;
};

/**
 * The controller is created once per root `Menu`/`ControlledMenu` and shared
 * through context with every descendant `MenuList` (including portal
 * submenus). It coalesces the entry-loss notifications produced by the
 * layout-effect cleanups of a single commit into one recovery pass that runs
 * after the whole tree has committed.
 */
export const createFocusRecoveryController = () => {
  const levels = new Set();
  let rootLevel = null;
  let batch = null;
  let disposed = false;

  const isInsideMenuTree = (element) => {
    if (!element || !rootLevel || !rootLevel.rootContainer) return false;
    if (rootLevel.rootContainer.contains(element)) return true;
    // Nodes belonging to a branch that was just removed are detached but
    // still carry the menu class names along their ancestor chain.
    let node = element;
    while (node && node.nodeType === 1) {
      if (
        node.classList &&
        (node.classList.contains(menuContainerClass) ||
          node.classList.contains(menuClass) ||
          node.classList.contains(menuItemSelectorClass))
      ) {
        return true;
      }
      node = node.parentNode;
    }
    return false;
  };

  const depthOf = (level) => {
    let depth = 0;
    let current = level;
    while (current && current.parent) {
      depth++;
      current = current.parent;
    }
    return depth;
  };

  // Creates the level descriptor for one `MenuList`. The descriptor itself is
  // pure data; `attachLevel` registers it with the controller from a layout
  // effect after the menu DOM and refs are available.
  const createLevel = ({ menuRef, anchorRef = null, parent = null }) => {
    const level = {
      id: ++levelSequence,
      menuRef,
      anchorRef,
      parent,
      isRoot: !parent,
      // Bound by `MenuList` in its layout effect.
      state: null,
      dispatch: null,
      ctx: null,
      rootContainer: null,
      anchorEntry: null,
      // The ordered entry elements as of the last committed render.
      order: [],
      // The entry element currently tracked as hover/focused at this level.
      hoverEntry: undefined,

      recordLoss(entry) {
        if (!batch) batch = { events: [], activeElement: null };
        // Capture the focused element while the commit is still tearing down
        // the old tree; it may be detached by the time the pass runs.
        const activeElement = getActiveElement();
        if (activeElement && activeElement !== document.body && !batch.activeElement) {
          batch.activeElement = activeElement;
        }
        batch.events.push({
          level,
          entry,
          // Freeze the pre-update sibling order for this level.
          oldOrder: this.order.slice()
        });
      },

      bind({ state, dispatch, ctx, rootContainer }) {
        this.state = state;
        this.dispatch = dispatch;
        this.ctx = ctx;
        this.rootContainer = rootContainer || null;
        this.anchorEntry = this.anchorRef ? this.anchorRef.current : null;
      },

      syncOrder() {
        const menuElement = this.menuRef.current;
        if (!menuElement || !this.state) return;
        const orderedNodes = menuElement.querySelectorAll(`.${menuItemSelectorClass}`);
        const sortedItems = this.state.items
          .slice()
          .sort((a, b) => indexOfNode(orderedNodes, a) - indexOfNode(orderedNodes, b));
        // A frozen snapshot of the committed sibling order. Loss notifications
        // capture it (copy) while item cleanups are splicing the live registry.
        this.order = sortedItems;
        // Reflect the same DOM order in the live registry used by the keyboard
        // navigation dispatch.
        this.state.items.splice(0, this.state.items.length, ...sortedItems);
        this.state.sorted = true;
        // The numeric hover index is only meaningful against the current DOM
        // order. After a commit that reordered entries it may point at the wrong
        // sibling; reset it so the next arrow dispatch resolves the position
        // from the currently hovered entry via `items.indexOf(item)`.
        this.state.hoverIndex = -1;
      },

      focusEntry(entry) {
        const focusElement =
          (this.state && this.state.focusMap && this.state.focusMap.get(entry)) || entry;
        if (focusElement && typeof focusElement.focus === 'function') {
          focusElement.focus(noScrollFocus);
        }
      },

      clearTimers() {
        // Clear the shared delayed open/close timer owned by this menu level.
        if (this.ctx && typeof this.ctx.off === 'function') this.ctx.off();
      }
    };
    return level;
  };

  const attachLevel = (level) => {
    levels.add(level);
    if (level.isRoot) rootLevel = level;
  };

  const resetBatch = () => {
    batch = null;
  };

  const findFocusLevel = (focusElement) => {
    if (focusElement) {
      let matched = null;
      for (const level of levels) {
        const menuElement = level.menuRef.current;
        if (menuElement && (menuElement === focusElement || menuElement.contains(focusElement))) {
          if (!matched || depthOf(level) > depthOf(matched)) matched = level;
        }
      }
      if (matched) return matched;
    }

    // Fallback: the deepest level that still tracks a hovered entry.
    let matched = null;
    for (const level of levels) {
      if (level.hoverEntry && (!matched || depthOf(level) > depthOf(matched))) {
        matched = level;
      }
    }
    return matched;
  };

  const findRecoveryDecision = (losses, focusLevel, activeElement) => {
    if (!focusLevel) return null;

    // Path of levels from the root menu down to the level holding focus.
    const path = [];
    let current = focusLevel;
    while (current) {
      path.unshift(current);
      current = current.parent;
    }

    const findLoss = (level, entry) =>
      losses.find((event) => event.level === level && event.entry === entry);

    // 1. A submenu branch edge along the focus path was removed or disabled.
    //    The shallowest broken edge wins: recover at the nearest still-alive
    //    parent level, and invalidate every deeper branch.
    for (let i = 0; i < path.length - 1; i++) {
      const parentLevel = path[i];
      const childLevel = path[i + 1];
      const anchorEntry = childLevel.anchorEntry;
      if (!anchorEntry) continue;
      const event = findLoss(parentLevel, anchorEntry);
      if (event) {
        return {
          level: parentLevel,
          focusedEntry: anchorEntry,
          event,
          invalidatedLevels: path.slice(i + 1)
        };
      }
    }

    // 2. The focused entry at the innermost level itself was removed/disabled.
    const focusLevelAtEnd = path[path.length - 1];
    const directLoss = losses.find((event) => {
      if (event.level !== focusLevelAtEnd) return false;
      if (event.entry === focusLevelAtEnd.hoverEntry) return true;
      if (activeElement && (event.entry === activeElement || event.entry.contains(activeElement))) {
        return true;
      }
      return false;
    });
    if (directLoss) {
      return {
        level: focusLevelAtEnd,
        focusedEntry: directLoss.entry,
        event: directLoss,
        invalidatedLevels: []
      };
    }

    return null;
  };

  const flushPass = (isOpen) => {
    const currentBatch = batch;
    batch = null;

    if (disposed || !currentBatch || currentBatch.events.length === 0) return;
    // The whole menu is closed/closing or unmounted: never initiate recovery.
    if (!isOpen || !rootLevel) return;

    // Dedupe notifications by entry identity and ignore transient cleanup
    // replays (e.g. StrictMode effect remount) where the same node is
    // registered again by the end of the commit.
    const losses = [];
    const seenEntries = new Set();
    for (const event of currentBatch.events) {
      if (seenEntries.has(event.entry)) continue;
      seenEntries.add(event.entry);
      const stillRegistered =
        event.level.state && event.level.state.items.indexOf(event.entry) !== -1;
      if (stillRegistered) continue;
      losses.push(event);
    }
    if (losses.length === 0) return;

    const activeElement = getActiveElement();
    const capturedFocus = currentBatch.activeElement;

    // Focus was on another menu or on the page before this update: do not
    // move focus into this menu.
    if (capturedFocus && !isInsideMenuTree(capturedFocus)) {
      return;
    }

    // The app explicitly moved focus to an external control during this
    // commit (the current active element is outside the tree and is not the
    // focus that was captured from the old menu): leave focus where the app
    // put it. Removal of the focused node itself lands on `document.body`,
    // which is handled by the recovery path below.
    if (
      activeElement &&
      activeElement !== document.body &&
      activeElement !== capturedFocus &&
      !isInsideMenuTree(activeElement)
    ) {
      return;
    }

    const focusElement =
      capturedFocus && isInsideMenuTree(capturedFocus) ? capturedFocus : activeElement;
    const focusLevel = findFocusLevel(focusElement);
    const decision = findRecoveryDecision(losses, focusLevel, focusElement);
    if (!decision) return;

    const { level, focusedEntry, invalidatedLevels } = decision;

    // Clear stale delayed open/close actions of the invalidated branch and of
    // the recovery level itself, so timers from the old tree cannot act on a
    // same-key component remounted later.
    level.clearTimers();
    invalidatedLevels.forEach((invalidatedLevel) => invalidatedLevel.clearTimers());

    const oldOrder =
      decision.event.oldOrder && decision.event.oldOrder.length
        ? decision.event.oldOrder
        : level.order;
    const targetEntry = selectNearestRecoveryEntry(oldOrder, focusedEntry);

    if (targetEntry) {
      level.hoverEntry = targetEntry;
      if (level.dispatch) level.dispatch(HoverActionTypes.SET, targetEntry);
      level.focusEntry(targetEntry);
    } else {
      // No available old sibling: stay on this level's menu container.
      level.hoverEntry = undefined;
      if (level.dispatch) level.dispatch(HoverActionTypes.RESET);
      const menuElement = level.menuRef.current;
      if (menuElement && typeof menuElement.focus === 'function') {
        menuElement.focus(noScrollFocus);
      }
    }
  };

  return {
    createLevel,
    attachLevel,
    flushPass,
    resetBatch,
    dispose() {
      disposed = true;
      levels.clear();
      rootLevel = null;
      batch = null;
    }
  };
};
