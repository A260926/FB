'use strict';

var constants = require('./constants.cjs');
var utils = require('./utils.cjs');

let levelSequence = 0;
const menuItemSelectorClass = `${constants.menuClass}__${constants.menuItemClass}`;
const getActiveElement = () => {
  if (typeof document === 'undefined') return null;
  return document.activeElement || null;
};
const isRecoveryEntryAvailable = entry => !!entry && entry.isConnected && entry.getAttribute('aria-disabled') !== 'true';
const selectNearestRecoveryEntry = (oldOrder, focusedEntry, isAvailable = isRecoveryEntryAvailable) => {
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
  for (const entry of oldOrder) {
    if (isAvailable(entry)) return entry;
  }
  return null;
};
const createFocusRecoveryController = () => {
  const levels = new Set();
  let rootLevel = null;
  let batch = null;
  let disposed = false;
  const isInsideMenuTree = element => {
    if (!element || !rootLevel || !rootLevel.rootContainer) return false;
    if (rootLevel.rootContainer.contains(element)) return true;
    let node = element;
    while (node && node.nodeType === 1) {
      if (node.classList && (node.classList.contains(constants.menuContainerClass) || node.classList.contains(constants.menuClass) || node.classList.contains(menuItemSelectorClass))) {
        return true;
      }
      node = node.parentNode;
    }
    return false;
  };
  const depthOf = level => {
    let depth = 0;
    let current = level;
    while (current && current.parent) {
      depth++;
      current = current.parent;
    }
    return depth;
  };
  const createLevel = ({
    menuRef,
    anchorRef = null,
    parent = null
  }) => {
    const level = {
      id: ++levelSequence,
      menuRef,
      anchorRef,
      parent,
      isRoot: !parent,
      state: null,
      dispatch: null,
      ctx: null,
      rootContainer: null,
      anchorEntry: null,
      order: [],
      hoverEntry: undefined,
      recordLoss(entry) {
        if (!batch) batch = {
          events: [],
          activeElement: null
        };
        const activeElement = getActiveElement();
        if (activeElement && activeElement !== document.body && !batch.activeElement) {
          batch.activeElement = activeElement;
        }
        batch.events.push({
          level,
          entry,
          oldOrder: this.order.slice()
        });
      },
      bind({
        state,
        dispatch,
        ctx,
        rootContainer
      }) {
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
        const sortedItems = this.state.items.slice().sort((a, b) => utils.indexOfNode(orderedNodes, a) - utils.indexOfNode(orderedNodes, b));
        this.order = sortedItems;
        this.state.items.splice(0, this.state.items.length, ...sortedItems);
        this.state.sorted = true;
        this.state.hoverIndex = -1;
      },
      focusEntry(entry) {
        const focusElement = this.state && this.state.focusMap && this.state.focusMap.get(entry) || entry;
        if (focusElement && typeof focusElement.focus === 'function') {
          focusElement.focus(constants.noScrollFocus);
        }
      },
      clearTimers() {
        if (this.ctx && typeof this.ctx.off === 'function') this.ctx.off();
      }
    };
    return level;
  };
  const attachLevel = level => {
    levels.add(level);
    if (level.isRoot) rootLevel = level;
  };
  const resetBatch = () => {
    batch = null;
  };
  const findFocusLevel = focusElement => {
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
    const path = [];
    let current = focusLevel;
    while (current) {
      path.unshift(current);
      current = current.parent;
    }
    const findLoss = (level, entry) => losses.find(event => event.level === level && event.entry === entry);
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
    const focusLevelAtEnd = path[path.length - 1];
    const directLoss = losses.find(event => {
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
  const flushPass = isOpen => {
    const currentBatch = batch;
    batch = null;
    if (disposed || !currentBatch || currentBatch.events.length === 0) return;
    if (!isOpen || !rootLevel) return;
    const losses = [];
    const seenEntries = new Set();
    for (const event of currentBatch.events) {
      if (seenEntries.has(event.entry)) continue;
      seenEntries.add(event.entry);
      const stillRegistered = event.level.state && event.level.state.items.indexOf(event.entry) !== -1;
      if (stillRegistered) continue;
      losses.push(event);
    }
    if (losses.length === 0) return;
    const activeElement = getActiveElement();
    const capturedFocus = currentBatch.activeElement;
    if (capturedFocus && !isInsideMenuTree(capturedFocus)) {
      return;
    }
    if (activeElement && activeElement !== document.body && activeElement !== capturedFocus && !isInsideMenuTree(activeElement)) {
      return;
    }
    const focusElement = capturedFocus && isInsideMenuTree(capturedFocus) ? capturedFocus : activeElement;
    const focusLevel = findFocusLevel(focusElement);
    const decision = findRecoveryDecision(losses, focusLevel, focusElement);
    if (!decision) return;
    const {
      level,
      focusedEntry,
      invalidatedLevels
    } = decision;
    level.clearTimers();
    invalidatedLevels.forEach(invalidatedLevel => invalidatedLevel.clearTimers());
    const oldOrder = decision.event.oldOrder && decision.event.oldOrder.length ? decision.event.oldOrder : level.order;
    const targetEntry = selectNearestRecoveryEntry(oldOrder, focusedEntry);
    if (targetEntry) {
      level.hoverEntry = targetEntry;
      if (level.dispatch) level.dispatch(constants.HoverActionTypes.SET, targetEntry);
      level.focusEntry(targetEntry);
    } else {
      level.hoverEntry = undefined;
      if (level.dispatch) level.dispatch(constants.HoverActionTypes.RESET);
      const menuElement = level.menuRef.current;
      if (menuElement && typeof menuElement.focus === 'function') {
        menuElement.focus(constants.noScrollFocus);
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

exports.createFocusRecoveryController = createFocusRecoveryController;
exports.isRecoveryEntryAvailable = isRecoveryEntryAvailable;
exports.selectNearestRecoveryEntry = selectNearestRecoveryEntry;
