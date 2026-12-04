import {closest} from 'shared/utils';

import Draggable from '../Draggable';

import {TreeSortableMoveEvent} from './TreeSortableEvent';

const onDragStart = Symbol('onDragStart');
const onDragMove = Symbol('onDragMove');
const onDragStop = Symbol('onDragStop');
const onDragStopped = Symbol('onDragStopped');
const onKeyDown = Symbol('onKeyDown');
const onTouchCancel = Symbol('onTouchCancel');
const updateCandidate = Symbol('updateCandidate');
const resolveHover = Symbol('resolveHover');
const candidateForHover = Symbol('candidateForHover');
const updateExpandTimer = Symbol('updateExpandTimer');
const clearExpandTimer = Symbol('clearExpandTimer');
const restoreStartPosition = Symbol('restoreStartPosition');
const resetDragState = Symbol('resetDragState');

const NODE_SELECTOR = 'li[data-node]';
const ROW_SELECTOR = '[data-row]';
const CHILDREN_SELECTOR = 'ol[data-children]';
const COLLAPSED_ATTRIBUTE = 'data-collapsed';

const ZONE_BEFORE = 'before';
const ZONE_AFTER = 'after';
const ZONE_INSIDE = 'inside';

/**
 * @const {Object} defaultOptions
 * @const {String} defaultOptions.draggable - Tree nodes are list items with a `data-node` attribute
 * @const {String} defaultOptions.handle - Dragging only starts from the node title row
 * @const {Number} defaultOptions.expandDelay - Time in ms the pointer has to rest on the
 * middle zone of a collapsed node row before it temporarily expands
 */
export const defaultOptions = {
  draggable: NODE_SELECTOR,
  handle: ROW_SELECTOR,
  expandDelay: 400,
};

/**
 * TreeSortable is built on top of Draggable and allows re-parenting of nested
 * lists. It works on a root `ol` whose `li[data-node]` children each own a
 * `[data-row]` title row and a (possibly empty) direct `ol[data-children]` list.
 * Dragging always carries the whole subtree and, while dragging, only the
 * temporary preview copy is moved around, so the original node and all of its
 * descendants keep their identity, listeners and sibling order once dropped.
 * @class TreeSortable
 * @module TreeSortable
 * @extends Draggable
 */
export default class TreeSortable extends Draggable {
  /**
   * TreeSortable constructor.
   * @constructs TreeSortable
   * @param {HTMLElement[]|NodeList|HTMLElement} containers - Root `ol` element(s) of the tree
   * @param {Object} options - Options for TreeSortable
   */
  constructor(containers = [], options = {}) {
    super(containers, {
      ...defaultOptions,
      ...options,
    });

    /**
     * The node being dragged (the original source element)
     * @property draggedNode
     * @type {HTMLElement|null}
     */
    this.draggedNode = null;

    /**
     * The list the dragged node started in
     * @property startContainer
     * @type {HTMLElement|null}
     */
    this.startContainer = null;

    /**
     * The sibling the dragged node was originally placed before
     * @property startNextSibling
     * @type {HTMLElement|null}
     */
    this.startNextSibling = null;

    /**
     * Last drop candidate, used to only fire `tree:move` on actual changes
     * @property lastCandidate
     * @type {Object|null}
     */
    this.lastCandidate = null;

    /**
     * Whether the last candidate was accepted (not canceled via `tree:move`)
     * @property lastCandidateAccepted
     * @type {Boolean}
     */
    this.lastCandidateAccepted = false;

    /**
     * Whether the pointer currently rests on a position the node could be dropped at
     * @property currentCandidateValid
     * @type {Boolean}
     */
    this.currentCandidateValid = false;

    /**
     * Nodes that were temporarily expanded by this drag operation
     * @property autoExpandedNodes
     * @type {Set}
     */
    this.autoExpandedNodes = new Set();

    /**
     * Nodes whose expanded state was actively changed through `setExpanded`
     * while dragging, e.g. via the panel's own expand buttons
     * @property userToggledNodes
     * @type {Set}
     */
    this.userToggledNodes = new Set();

    /**
     * Collapsed node the pointer is currently waiting on to expand
     * @property expandPendingNode
     * @type {HTMLElement|null}
     */
    this.expandPendingNode = null;

    /**
     * Timeout ID for the pending expand operation
     * @property expandTimeoutID
     * @type {Number|null}
     */
    this.expandTimeoutID = null;

    this.cancelRequested = false;
    this.stopResolution = null;
    this.lastDragMoveEvent = null;

    this[onDragStart] = this[onDragStart].bind(this);
    this[onDragMove] = this[onDragMove].bind(this);
    this[onDragStop] = this[onDragStop].bind(this);
    this[onDragStopped] = this[onDragStopped].bind(this);
    this[onKeyDown] = this[onKeyDown].bind(this);
    this[onTouchCancel] = this[onTouchCancel].bind(this);

    this.on('drag:start', this[onDragStart])
      .on('drag:move', this[onDragMove])
      .on('drag:stop', this[onDragStop])
      .on('drag:stopped', this[onDragStopped]);

    document.addEventListener('keydown', this[onKeyDown]);
    document.addEventListener('touchcancel', this[onTouchCancel]);
  }

  /**
   * Destroys TreeSortable instance. Cancels an ongoing drag operation first,
   * so the dragged node returns to its start position.
   */
  destroy() {
    if (this.isDragging()) {
      this.cancel();
    }

    this[clearExpandTimer]();
    document.removeEventListener('keydown', this[onKeyDown]);
    document.removeEventListener('touchcancel', this[onTouchCancel]);

    super.destroy();

    this.off('drag:start', this[onDragStart])
      .off('drag:move', this[onDragMove])
      .off('drag:stop', this[onDragStop])
      .off('drag:stopped', this[onDragStopped]);
  }

  /**
   * Cancels the current drag operation. The dragged node returns to the list
   * and sibling position it started from, and branches that were only
   * expanded temporarily by this drag are collapsed again.
   */
  cancel() {
    if (!this.isDragging()) {
      return;
    }

    this.cancelRequested = true;
    super.cancel();
  }

  /**
   * Expands or collapses a node, meant for the panel's own expand buttons.
   * Changes made through this method while dragging are treated as intentional
   * and are left untouched when the drag operation restores expanded states.
   * @param {HTMLElement} node - The `li[data-node]` to expand or collapse
   * @param {Boolean} expanded - Whether the node should be expanded
   * @return {TreeSortable}
   */
  setExpanded(node, expanded) {
    if (!(node instanceof HTMLElement)) {
      return this;
    }

    if (this.isDragging()) {
      this.userToggledNodes.add(node);
    }

    setExpandedState(node, expanded);

    return this;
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

    const {originalSource} = event;

    this.draggedNode = originalSource;
    this.startContainer = originalSource.parentNode;
    this.startNextSibling = originalSource.nextElementSibling;

    this.lastCandidate = null;
    this.lastCandidateAccepted = false;
    this.currentCandidateValid = false;
    this.cancelRequested = false;
    this.stopResolution = null;
    this.lastDragMoveEvent = null;
    this.autoExpandedNodes = new Set();
    this.userToggledNodes = new Set();
    this[clearExpandTimer]();
  }

  /**
   * Drag move handler
   * @private
   * @param {DragMoveEvent} event - Drag move event
   */
  [onDragMove](event) {
    const {sensorEvent} = event;

    // Draggable replays a synthetic initial move right after drag start,
    // carrying the cloned `drag:start` sensor event. It holds no actual
    // pointer position, so it must not affect candidates or expand timers.
    if (!sensorEvent || sensorEvent.type !== 'drag:move') {
      return;
    }

    this.lastDragMoveEvent = event;
    this[updateCandidate](event);
  }

  /**
   * Drag stop handler. Reverts the whole drag operation when the pointer
   * rests on an illegal position or a cancel was requested, instead of
   * committing the last accepted preview position.
   * @private
   * @param {DragStopEvent} event - Drag stop event
   */
  [onDragStop](event) {
    this[clearExpandTimer]();

    if (this.cancelRequested || !this.currentCandidateValid) {
      event.cancel();
    }

    this.stopResolution = event.canceled() ? 'revert' : 'commit';
  }

  /**
   * Drag stopped handler. Restores the start position on revert and
   * collapses branches that were only expanded in passing.
   * @private
   */
  [onDragStopped]() {
    if (this.stopResolution === 'commit') {
      for (const node of this.autoExpandedNodes) {
        if (this.userToggledNodes.has(node)) {
          continue;
        }

        const housesDroppedNode =
          node === this.draggedNode || node.contains(this.draggedNode);

        if (!housesDroppedNode) {
          setExpandedState(node, false);
        }
      }
    } else {
      this[restoreStartPosition]();

      for (const node of this.autoExpandedNodes) {
        if (this.userToggledNodes.has(node)) {
          continue;
        }

        setExpandedState(node, false);
      }
    }

    this[resetDragState]();
  }

  /**
   * Keydown handler, cancels the drag operation on Escape
   * @private
   * @param {KeyboardEvent} event - Keyboard event
   */
  [onKeyDown](event) {
    if (event.key === 'Escape' && this.isDragging()) {
      this.cancel();
    }
  }

  /**
   * Touch cancel handler. Flags the cancel request before the touch sensor
   * turns the `touchcancel` into a drag stop, so the stop reverts the drag
   * operation instead of committing the current position.
   * @private
   */
  [onTouchCancel]() {
    if (this.isDragging()) {
      this.cancelRequested = true;
    }
  }

  /**
   * Computes the drop candidate for the current pointer position and applies
   * it to the preview copy, firing a cancelable `tree:move` event first
   * whenever the candidate actually changed
   * @private
   * @param {DragMoveEvent} dragEvent - Drag move event
   */
  [updateCandidate](dragEvent) {
    if (!this.dragging || !this.source) {
      return;
    }

    const {sensorEvent} = dragEvent;
    const hover = this[resolveHover](sensorEvent.target, sensorEvent.clientY);

    this[updateExpandTimer](hover);

    const candidate = hover ? this[candidateForHover](hover) : null;

    if (!candidate) {
      // Illegal or pending position: keep the last accepted preview position
      this.currentCandidateValid = false;
      return;
    }

    const unchanged =
      this.lastCandidate &&
      this.lastCandidate.parent === candidate.parent &&
      this.lastCandidate.before === candidate.before;

    if (unchanged) {
      this.currentCandidateValid = this.lastCandidateAccepted;
      return;
    }

    const moveEvent = new TreeSortableMoveEvent({
      dragEvent,
      node: this.draggedNode,
      parent: candidate.parent,
      before: candidate.before,
    });

    this.trigger(moveEvent);
    this.lastCandidate = candidate;

    if (moveEvent.canceled()) {
      this.lastCandidateAccepted = false;
      this.currentCandidateValid = false;
      this[clearExpandTimer]();
      return;
    }

    candidate.parent.insertBefore(this.source, candidate.before);

    this.lastCandidateAccepted = true;
    this.currentCandidateValid = true;
  }

  /**
   * Resolves which part of the tree the pointer is over. Drop positions are
   * derived from title row heights only, never from a subtree's outer frame.
   * @private
   * @param {HTMLElement} target - Element currently under the pointer
   * @param {Number} clientY - Pointer position
   * @return {Object|null} Hover description with `node` and `zone`, `root` for
   * empty root lists, or `null` when over an illegal position
   */
  [resolveHover](target, clientY) {
    const root = target ? closest(target, this.containers) : null;

    if (!root) {
      return null;
    }

    const row = closest(target, ROW_SELECTOR);

    if (row && root.contains(row)) {
      const node = closest(row, NODE_SELECTOR);

      if (!node || this.isDraggedSubtree(node)) {
        return null;
      }

      const rect = row.getBoundingClientRect();
      const third = rect.height / 3;
      const offsetY = clientY - rect.top;

      let zone = ZONE_INSIDE;

      if (offsetY < third) {
        zone = ZONE_BEFORE;
      } else if (offsetY >= rect.height - third) {
        zone = ZONE_AFTER;
      }

      return {node, row, zone};
    }

    if (this.isListEmpty(root)) {
      return {root};
    }

    return null;
  }

  /**
   * Maps a hover description to a drop candidate
   * @private
   * @param {Object} hover - Hover description
   * @return {Object|null} Candidate with `parent` list and `before` reference,
   * or `null` when the position is not (yet) droppable
   */
  [candidateForHover](hover) {
    if (hover.root) {
      return {parent: hover.root, before: null};
    }

    const {node, zone} = hover;

    if (zone === ZONE_BEFORE) {
      return {parent: node.parentNode, before: this.normalizeBefore(node)};
    }

    if (zone === ZONE_AFTER) {
      return {
        parent: node.parentNode,
        before: this.normalizeBefore(node.nextElementSibling),
      };
    }

    if (node.hasAttribute(COLLAPSED_ATTRIBUTE)) {
      // Collapsed branches only accept the preview once the expand delay elapsed
      return null;
    }

    return {parent: this.getChildrenList(node, true), before: null};
  }

  /**
   * Starts or clears the delayed expansion of collapsed nodes based on the
   * current hover position. The wait is canceled whenever the pointer leaves
   * the row, moves to the top or bottom zone, or leaves the tree, so a stale
   * timer can never expand a branch that is hovered later.
   * @private
   * @param {Object|null} hover - Current hover description
   */
  [updateExpandTimer](hover) {
    const target =
      hover &&
      hover.node &&
      hover.zone === ZONE_INSIDE &&
      hover.node.hasAttribute(COLLAPSED_ATTRIBUTE)
        ? hover.node
        : null;

    if (target === this.expandPendingNode) {
      return;
    }

    this[clearExpandTimer]();

    if (!target) {
      return;
    }

    this.expandPendingNode = target;

    this.expandTimeoutID = window.setTimeout(() => {
      this.expandTimeoutID = null;
      this.expandPendingNode = null;

      if (!this.dragging || !target.hasAttribute(COLLAPSED_ATTRIBUTE)) {
        return;
      }

      this.autoExpandedNodes.add(target);
      setExpandedState(target, true);

      // Allow the preview to enter the freshly expanded branch
      if (this.lastDragMoveEvent) {
        this[updateCandidate](this.lastDragMoveEvent);
      }
    }, this.options.expandDelay);
  }

  /**
   * Clears a pending expand timer
   * @private
   */
  [clearExpandTimer]() {
    if (this.expandTimeoutID) {
      clearTimeout(this.expandTimeoutID);
      this.expandTimeoutID = null;
    }

    this.expandPendingNode = null;
  }

  /**
   * Moves the dragged node back into the list and before the sibling it
   * started from. Appends instead when the reference was removed by the app
   * in the meantime. Nodes the app added elsewhere are left alone.
   * @private
   */
  [restoreStartPosition]() {
    const node = this.draggedNode;
    const container = this.startContainer;

    if (!node || !container) {
      return;
    }

    const reference = this.startNextSibling;
    const before =
      reference && reference.parentNode === container ? reference : null;
    const inPlace =
      node.parentNode === container && node.nextElementSibling === before;

    if (inPlace) {
      return;
    }

    if (before) {
      container.insertBefore(node, before);
    } else {
      container.appendChild(node);
    }
  }

  /**
   * Resets all per-drag state
   * @private
   */
  [resetDragState]() {
    this.draggedNode = null;
    this.startContainer = null;
    this.startNextSibling = null;
    this.lastCandidate = null;
    this.lastCandidateAccepted = false;
    this.currentCandidateValid = false;
    this.cancelRequested = false;
    this.stopResolution = null;
    this.lastDragMoveEvent = null;
    this.autoExpandedNodes = new Set();
    this.userToggledNodes = new Set();
    this[clearExpandTimer]();
  }

  /**
   * Returns true when the given node is the dragged node itself or one of its
   * descendants, including descendants of the temporary preview copy. Such
   * nodes can never become drop targets, so a subtree can never be dropped
   * into itself.
   * @param {HTMLElement} node - Node to check
   * @return {Boolean}
   */
  isDraggedSubtree(node) {
    const {originalSource, source} = this;

    return Boolean(
      node === originalSource ||
        node === source ||
        (originalSource && originalSource.contains(node)) ||
        (source && source.contains(node)),
    );
  }

  /**
   * Returns true when the list holds no tree nodes, ignoring the dragged
   * node and the temporary preview copy
   * @param {HTMLElement} list - List to check
   * @return {Boolean}
   */
  isListEmpty(list) {
    for (const child of list.children) {
      if (
        child.matches(NODE_SELECTOR) &&
        child !== this.source &&
        child !== this.originalSource
      ) {
        return false;
      }
    }

    return true;
  }

  /**
   * Returns the direct `ol[data-children]` list of a node, creating it on
   * demand when requested
   * @param {HTMLElement} node - Node whose children list is requested
   * @param {Boolean} create - Whether to create a missing list
   * @return {HTMLElement|null}
   */
  getChildrenList(node, create = false) {
    for (const child of node.children) {
      if (child.matches(CHILDREN_SELECTOR)) {
        return child;
      }
    }

    if (!create) {
      return null;
    }

    const list = document.createElement('ol');

    list.setAttribute('data-children', '');
    node.appendChild(list);

    return list;
  }

  /**
   * Normalizes an insertion reference by skipping the temporary preview copy
   * and the hidden original node, so equivalent positions compare equal
   * @param {HTMLElement|null} reference - Reference element
   * @return {HTMLElement|null}
   */
  normalizeBefore(reference) {
    let current = reference;

    while (
      current &&
      (current === this.source || current === this.originalSource)
    ) {
      current = current.nextElementSibling;
    }

    return current;
  }
}

/**
 * Applies the expanded state to a node by toggling its `data-collapsed` attribute
 * @param {HTMLElement} node - Node to update
 * @param {Boolean} expanded - Whether the node should be expanded
 */
function setExpandedState(node, expanded) {
  if (expanded) {
    node.removeAttribute(COLLAPSED_ATTRIBUTE);
  } else {
    node.setAttribute(COLLAPSED_ATTRIBUTE, '');
  }
}
