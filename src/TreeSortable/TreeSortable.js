import {closest} from 'shared/utils';

import Draggable from '../Draggable';

import {TreeMoveEvent} from './TreeSortableEvent';

const onDragStart = Symbol('onDragStart');
const onDragMove = Symbol('onDragMove');
const onDragStop = Symbol('onDragStop');
const onKeyDown = Symbol('onKeyDown');

const nodeSelector = 'li[data-node]';
const rowSelector = '[data-row]';
const childrenSelector = 'ol[data-children]';

const previewClass = 'tree-sortable-source--preview';
const rowBeforeClass = 'tree-sortable-row--insert-before';
const rowAfterClass = 'tree-sortable-row--insert-after';
const rowChildClass = 'tree-sortable-row--insert-child';
const listChildClass = 'tree-sortable-list--insert-child';

const markerClasses = [
  rowBeforeClass,
  rowAfterClass,
  rowChildClass,
  listChildClass,
];

/**
 * TreeSortable is built on top of Draggable and allows re-parenting nested
 * tree nodes. Nodes can only be picked up by their title row and carry their
 * complete subtree while dragging. Drop zones are derived from the title row
 * height: the top third inserts before the node, the bottom third inserts
 * after it and the middle third appends to the node's children.
 * @class TreeSortable
 * @module TreeSortable
 * @extends Draggable
 */
export default class TreeSortable extends Draggable {
  /**
   * TreeSortable constructor.
   * @constructs TreeSortable
   * @param {HTMLElement[]|NodeList|HTMLElement} containers - Root `ol` of the tree
   * @param {Object} options - Options for TreeSortable
   * @param {Number} [options.expandDelay=400] - Hover time before a collapsed
   * node is expanded temporarily
   */
  constructor(containers = [], options = {}) {
    const root =
      containers instanceof NodeList || containers instanceof Array
        ? containers[0]
        : containers;

    super(root, {
      ...options,
      // only the title row can pick up a node
      handle: rowSelector,
      draggable: nodeSelector,
    });

    /**
     * Root list of the tree
     * @property root
     * @type {HTMLElement}
     */
    this.root = root;

    /**
     * Time in milliseconds a collapsed node has to be hovered in its middle
     * zone before it is expanded temporarily
     * @property expandDelay
     * @type {Number}
     * @default 400
     */
    this.expandDelay =
      typeof options.expandDelay === 'number' ? options.expandDelay : 400;

    /**
     * Internal drag state, `null` while no drag is in progress
     * @property treeState
     * @type {Object|null}
     */
    this.treeState = null;

    this[onDragStart] = this[onDragStart].bind(this);
    this[onDragMove] = this[onDragMove].bind(this);
    this[onDragStop] = this[onDragStop].bind(this);
    this[onKeyDown] = this[onKeyDown].bind(this);

    document.addEventListener('keydown', this[onKeyDown]);

    this.on('drag:start', this[onDragStart])
      .on('drag:move', this[onDragMove])
      .on('drag:stop', this[onDragStop]);
  }

  /**
   * Destroys TreeSortable instance. A drag in progress is canceled and the
   * dragged node is returned to its original parent and sibling position.
   */
  destroy() {
    if (this.treeState && this.dragging) {
      this.treeState.canceled = true;
      this.clearExpandTimer();
      this.cancel();
    }

    document.removeEventListener('keydown', this[onKeyDown]);

    this.off('drag:start', this[onDragStart])
      .off('drag:move', this[onDragMove])
      .off('drag:stop', this[onDragStop]);

    super.destroy();
  }

  /**
   * Cancels the current drag immediately and restores the original position.
   */
  cancel() {
    if (this.treeState) {
      this.treeState.canceled = true;
    }

    this.clearExpandTimer();
    super.cancel();
  }

  /**
   * Expands or collapses a node. Intended for the panel's own expand button.
   * Toggles made through this method are treated as user intent and survive a
   * canceled drag.
   * @param {HTMLElement} node - A `li[data-node]` element
   * @param {Boolean} expanded - Desired expanded state
   */
  setExpanded(node, expanded) {
    if (!node || !node.matches || !node.matches(nodeSelector)) {
      return;
    }

    if (expanded) {
      node.removeAttribute('data-collapsed');
    } else {
      node.setAttribute('data-collapsed', '');
    }

    if (this.treeState) {
      this.treeState.userExpanded.add(node);
    }
  }

  /**
   * Returns whether a node is currently collapsed.
   * @param {HTMLElement} node - A `li[data-node]` element
   * @return {Boolean}
   */
  isCollapsed(node) {
    return Boolean(node && node.hasAttribute('data-collapsed'));
  }

  /**
   * Drag start handler
   * @private
   * @param {DragStartEvent} event - Drag start event
   */
  [onDragStart](event) {
    if (event.canceled()) {
      return;
    }

    const originalNode = event.originalSource;
    const startParent = originalNode.parentNode;
    const startBefore = originalNode.nextElementSibling;
    const initialCollapsed = new Set();

    this.root.querySelectorAll(nodeSelector).forEach((node) => {
      if (node.hasAttribute('data-collapsed')) {
        initialCollapsed.add(node);
      }
    });

    this.treeState = {
      originalNode,
      startParent,
      startBefore,
      preview: this.source,
      // last accepted candidate, kept while hovering illegal positions
      candidate: null,
      // whether the pointer currently resolves to an accepted legal candidate
      currentLegal: false,
      // child lists created lazily while hovering a leaf's middle zone
      createdLists: new Set(),
      // detached lists memoized per owner node until their candidate is accepted
      detachedLists: new Map(),
      lastEvent: event,
      expandTimer: null,
      expandTarget: null,
      autoExpanded: new Set(),
      userExpanded: new Set(),
      initialCollapsed,
      canceled: false,
    };

    this.source.classList.add(previewClass);
  }

  /**
   * Drag move handler
   * @private
   * @param {DragMoveEvent} event - Drag move event
   */
  [onDragMove](event) {
    if (!this.dragging || !this.treeState || event.canceled()) {
      return;
    }

    this.evaluateCandidate(event);
  }

  /**
   * Drag stop handler. Either commits the current legal candidate or reverts
   * the whole drag when it was canceled, touch-canceled or ended outside the
   * tree on an illegal position.
   * @private
   * @param {DragStopEvent} event - Drag stop event
   */
  [onDragStop](event) {
    const state = this.treeState;

    if (!state) {
      return;
    }

    this.clearExpandTimer();

    const sensorType =
      event.sensorEvent &&
      event.sensorEvent.originalEvent &&
      event.sensorEvent.originalEvent.type;
    const touchCanceled = sensorType === 'touchcancel';

    if (
      state.canceled ||
      touchCanceled ||
      !state.currentLegal ||
      !state.candidate
    ) {
      this.removeMarkers();
      this.revertNode(state);
      this.removeCreatedLists(state);
      this.restoreExpansion(state, false);
      // prevent Draggable from placing the original node at the preview spot
      event.cancel();
    } else {
      this.restoreExpansion(state, true);
      this.removeCreatedLists(state);
      this.removeMarkers();
    }

    this.treeState = null;
  }

  /**
   * Keyboard handler, Escape cancels the drag
   * @private
   * @param {KeyboardEvent} event - Key down event
   */
  [onKeyDown](event) {
    if (this.dragging && event.key === 'Escape') {
      this.cancel();
    }
  }

  /**
   * Resolves the drop candidate for the current pointer position and schedules
   * or cancels the delayed expansion of collapsed nodes.
   * @private
   * @param {DragMoveEvent} event - Drag move event
   */
  evaluateCandidate(event) {
    const state = this.treeState;
    const {sensorEvent} = event;
    const {target} = sensorEvent;

    // Synthetic moves over the dragged preview or mirror (e.g. the drag start
    // animation frame re-dispatch) carry no new hit information and must not
    // cancel a pending expansion or reset the current candidate
    if (this.isDragOwnedTarget(target)) {
      return;
    }

    state.lastEvent = event;

    const overNode = this.findOverNode(target);

    if (!overNode) {
      this.clearExpandTimer();

      if (this.isRootEmptyForDrop(target)) {
        this.applyCandidate(
          {parent: this.root, before: null, marker: null},
          event,
        );
      } else {
        // outside the tree or an illegal target: keep the last legal preview
        this.applyCandidate(null, event);
      }

      return;
    }

    const row = this.getRow(overNode);
    const zone = this.getZone(row, sensorEvent.clientY);

    if (zone === 'middle') {
      if (this.isCollapsed(overNode)) {
        // waiting on the expand delay: the collapsed node is not a target yet
        this.scheduleExpansion(overNode);
        this.applyCandidate(null, event);
        return;
      }

      this.clearExpandTimer();

      const existingList = this.getExistingChildrenList(overNode);
      const detached = !existingList;
      const parent = existingList || this.getDetachedChildrenList(overNode);

      this.applyCandidate(
        {
          // a missing child list stays detached, so the cancelable tree:move
          // event fires before any DOM mutation and is only attached once the
          // candidate is accepted
          parent,
          ownerNode: overNode,
          detached,
          before: null,
          marker: {row, type: 'child'},
        },
        event,
      );
    } else {
      this.clearExpandTimer();

      const parent = overNode.parentNode;
      const before = this.normalizeBefore(
        parent,
        zone === 'before' ? overNode : overNode.nextElementSibling,
      );
      const marker = {
        row,
        type: zone === 'before' ? 'before' : 'after',
      };

      this.applyCandidate({parent, before, marker}, event);
    }
  }

  /**
   * Applies a candidate when it actually changed and fires a cancelable
   * `tree:move` event before touching the DOM. A rejected candidate or an
   * illegal position leaves the last legal preview in place.
   * @private
   * @param {Object|null} candidate - Candidate description or `null`
   * @param {DragEvent} dragEvent - The triggering drag event
   */
  applyCandidate(candidate, dragEvent) {
    const state = this.treeState;

    if (!candidate) {
      state.currentLegal = false;
      return;
    }

    if (this.isSameCandidate(candidate, state.candidate)) {
      state.currentLegal = true;
      return;
    }

    const treeMoveEvent = new TreeMoveEvent({
      ...dragEvent.data,
      dragEvent,
      node: state.originalNode,
      parent: candidate.parent,
      before: candidate.before,
    });

    this.trigger(treeMoveEvent);

    if (treeMoveEvent.canceled()) {
      this.clearExpandTimer();
      state.currentLegal = false;
      return;
    }

    state.candidate = candidate;
    state.currentLegal = true;
    this.movePreview(candidate);
    this.renderMarkers(candidate);
  }

  /**
   * Moves the preview node (the Draggable source clone) to the candidate,
   * attaching a lazily created child list only once the candidate was accepted.
   * @private
   * @param {Object} candidate - Candidate description
   */
  movePreview(candidate) {
    const {parent, before} = candidate;

    if (candidate.detached) {
      candidate.ownerNode.appendChild(parent);
      this.treeState.createdLists.add(parent);
      this.treeState.detachedLists.delete(candidate.ownerNode);
      candidate.detached = false;
    }

    if (before && before.parentNode === parent) {
      parent.insertBefore(this.source, before);
    } else {
      parent.appendChild(this.source);
    }
  }

  /**
   * Creates (or reuses) a detached child list for a node that has none yet.
   * The list is only attached after its `tree:move` candidate is accepted.
   * @private
   * @param {HTMLElement} node - Owner node
   * @return {HTMLElement}
   */
  getDetachedChildrenList(node) {
    const {detachedLists} = this.treeState;

    if (!detachedLists.has(node)) {
      const list = document.createElement('ol');

      list.setAttribute('data-children', '');
      detachedLists.set(node, list);
    }

    return detachedLists.get(node);
  }

  /**
   * Schedules the temporary expansion of a collapsed node.
   * @private
   * @param {HTMLElement} node - Collapsed hovered node
   */
  scheduleExpansion(node) {
    const state = this.treeState;

    if (state.expandTarget === node && state.expandTimer !== null) {
      return;
    }

    this.clearExpandTimer();
    state.expandTarget = node;
    state.expandTimer = setTimeout(() => {
      if (!this.treeState || this.treeState !== state) {
        return;
      }

      state.expandTimer = null;
      state.expandTarget = null;

      if (!node.isConnected || !this.isCollapsed(node)) {
        return;
      }

      state.autoExpanded.add(node);
      node.removeAttribute('data-collapsed');

      if (state.lastEvent) {
        this.evaluateCandidate(state.lastEvent);
      }
    }, this.expandDelay);
  }

  /**
   * Cancels any pending expansion so a stale timer can never expand a branch
   * the pointer has already left.
   */
  clearExpandTimer() {
    const state = this.treeState;

    if (!state || state.expandTimer === null) {
      return;
    }

    clearTimeout(state.expandTimer);
    state.expandTimer = null;
    state.expandTarget = null;
  }

  /**
   * Restores collapsed state for branches opened automatically while passing
   * over them. On a committed drop the branches that now contain the moved
   * subtree stay expanded; user toggles are always preserved.
   * @private
   * @param {Object} state - Current drag state
   * @param {Boolean} committed - Whether the drag was committed
   */
  restoreExpansion(state, committed) {
    state.autoExpanded.forEach((node) => {
      if (!node.isConnected || state.userExpanded.has(node)) {
        return;
      }

      // the preview marks the final location of the original subtree
      if (committed && node.contains(state.preview)) {
        return;
      }

      if (state.initialCollapsed.has(node)) {
        node.setAttribute('data-collapsed', '');
      }
    });
  }

  /**
   * Returns the dragged original node to the parent list and sibling reference
   * captured at drag start. When the reference was removed by the application
   * the node is appended instead. No other node is rebuilt or removed.
   * @private
   * @param {Object} state - Current drag state
   */
  revertNode(state) {
    const {originalNode, startParent, startBefore} = state;

    originalNode.remove();

    if (
      startParent.isConnected &&
      startBefore &&
      startBefore.parentNode === startParent
    ) {
      startParent.insertBefore(originalNode, startBefore);
    } else if (startParent.isConnected) {
      startParent.appendChild(originalNode);
    }

    originalNode.style.display = '';
  }

  /**
   * Finds the node under the pointer, ignoring the dragged subtree, the live
   * preview (including its cloned descendants) and anything outside the tree.
   * @private
   * @param {HTMLElement} target - Element reported by the sensor
   * @return {HTMLElement|null}
   */
  findOverNode(target) {
    const state = this.treeState;

    if (!target) {
      return null;
    }

    const node = closest(target, nodeSelector);

    if (!node || !this.root.contains(node)) {
      return null;
    }

    if (node === state.preview || state.preview.contains(node)) {
      return null;
    }

    const {originalNode} = state;

    // an ancestor can never be dropped into one of its own descendants
    if (node === originalNode || originalNode.contains(node)) {
      return null;
    }

    return node;
  }

  /**
   * Checks whether the reported target belongs to the dragged element itself
   * (live preview or mirror), meaning the event carries no real hit target.
   * @private
   * @param {HTMLElement} target - Element reported by the sensor
   * @return {Boolean}
   */
  isDragOwnedTarget(target) {
    if (!target) {
      return false;
    }

    if (
      this.mirror &&
      (target === this.mirror || this.mirror.contains(target))
    ) {
      return true;
    }

    return (
      target === this.source || (this.source && this.source.contains(target))
    );
  }

  /**
   * Allows dropping directly into the root list when the only elements in it
   * belong to the drag itself (hidden original, preview and mirror).
   * @private
   * @param {HTMLElement} target - Element reported by the sensor
   * @return {Boolean}
   */
  isRootEmptyForDrop(target) {
    if (!target || !this.root.contains(target)) {
      return false;
    }

    const state = this.treeState;
    const hasOtherNode = [...this.root.children].some((child) => {
      if (!child.matches || !child.matches(nodeSelector)) {
        return false;
      }

      return (
        child !== state.preview &&
        child !== state.originalNode &&
        child !== this.mirror
      );
    });

    return !hasOtherNode;
  }

  /**
   * Returns the direct title row of a node.
   * @private
   * @param {HTMLElement} node - A tree node
   * @return {HTMLElement}
   */
  getRow(node) {
    return node.querySelector(`:scope > ${rowSelector}`);
  }

  /**
   * Returns the direct children list of a node.
   * @private
   * @param {HTMLElement} node - A tree node
   * @return {HTMLElement|null}
   */
  getExistingChildrenList(node) {
    return node.querySelector(`:scope > ${childrenSelector}`);
  }

  /**
   * Removes all child lists that were created lazily during the drag when they
   * stayed empty, so a canceled or re-routed drag does not leave extra markup.
   * @private
   * @param {Object} state - Current drag state
   */
  removeCreatedLists(state) {
    state.createdLists.forEach((list) => {
      if (list.isConnected && !list.children.length) {
        list.remove();
      }
    });
  }

  /**
   * Maps the pointer position within a title row to its drop zone.
   * @private
   * @param {HTMLElement} row - Title row element
   * @param {Number} clientY - Pointer y coordinate
   * @return {String} 'before' | 'middle' | 'after'
   */
  getZone(row, clientY) {
    const rect = row.getBoundingClientRect();
    const offset = clientY - rect.top;

    if (offset < rect.height / 3) {
      return 'before';
    }

    if (offset > (rect.height * 2) / 3) {
      return 'after';
    }

    return 'middle';
  }

  /**
   * Skips the hidden dragged node and its preview when resolving a reference
   * sibling, treating such references as an append.
   * @private
   * @param {HTMLElement} parent - Parent list
   * @param {HTMLElement|null} before - Candidate reference sibling
   * @return {HTMLElement|null}
   */
  normalizeBefore(parent, before) {
    if (!before || before === this.source || before === this.originalSource) {
      return null;
    }

    if (before.parentNode !== parent) {
      return null;
    }

    return before;
  }

  /**
   * Compares two candidates by parent and reference sibling.
   * @private
   * @param {Object|null} candidate - First candidate
   * @param {Object|null} other - Second candidate
   * @return {Boolean}
   */
  isSameCandidate(candidate, other) {
    if (candidate === other) {
      return true;
    }

    if (!candidate || !other) {
      return false;
    }

    return (
      candidate.parent === other.parent && candidate.before === other.before
    );
  }

  /**
   * Adds the preview marker classes for a candidate.
   * @private
   * @param {Object} candidate - Candidate description
   */
  renderMarkers(candidate) {
    this.removeMarkers();

    if (!candidate.marker) {
      return;
    }

    const {row, type} = candidate.marker;

    if (type === 'before') {
      row.classList.add(rowBeforeClass);
    } else if (type === 'after') {
      row.classList.add(rowAfterClass);
    } else {
      row.classList.add(rowChildClass);
      candidate.parent.classList.add(listChildClass);
    }
  }

  /**
   * Removes every preview marker class from the tree.
   */
  removeMarkers() {
    markerClasses.forEach((className) => {
      this.root
        .querySelectorAll(`.${className}`)
        .forEach((element) => element.classList.remove(className));
    });
  }
}
