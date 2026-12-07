import {closest} from 'shared/utils';

import Sensor from '../Sensor';
import {
  DragStartSensorEvent,
  DragMoveSensorEvent,
  DragStopSensorEvent,
} from '../SensorEvent';

const onKeyDown = Symbol('onKeyDown');
const onDragStop = Symbol('onDragStop');
const startSession = Symbol('startSession');
const handleSessionKey = Symbol('handleSessionKey');
const moveCandidate = Symbol('moveCandidate');
const commitSession = Symbol('commitSession');
const cancelSession = Symbol('cancelSession');
const getDraggableChildren = Symbol('getDraggableChildren');

const SPACE_KEYS = new Set([' ', 'Spacebar', 'Space']);
const ESCAPE_KEYS = new Set(['Escape', 'Esc']);
const ARROW_KEYS = {
  ArrowUp: 'up',
  Up: 'up',
  ArrowDown: 'down',
  Down: 'down',
  ArrowLeft: 'left',
  Left: 'left',
  ArrowRight: 'right',
  Right: 'right',
};

const EDITABLE_TAGS = new Set(['INPUT', 'TEXTAREA', 'SELECT']);

/**
 * Keyboard sensor.
 *
 * Opt-in sensor (pass it through the `sensors` option) that lets users sort a
 * fixed, non-nested list with the keyboard:
 *
 * - Focus the draggable element itself or its configured `handle`, then press
 *   Space to pick the item up.
 * - ArrowUp/ArrowDown move the item past the previous/next direct draggable
 *   sibling in the same container.
 * - ArrowLeft/ArrowRight move it to the previous/next configured container,
 *   keeping its logical index (appended when the target is shorter; empty
 *   containers are valid targets).
 * - Space commits the preview order; Escape (or `draggable.cancel()` /
 *   `destroy()` while a session is active) restores the start position.
 *
 * Unlike pointer sensors, keyboard sessions drive the existing Draggable /
 * Sortable event pipeline in direct mode: the original node is moved in place
 * (no clone or mirror), so the same focused handle, business listeners, form
 * values and node identity survive the whole session and no duplicate
 * same-id subtree is ever created.
 *
 * @class KeyboardSensor
 * @module KeyboardSensor
 * @extends Sensor
 */
export default class KeyboardSensor extends Sensor {
  /**
   * KeyboardSensor constructor.
   * @constructs KeyboardSensor
   * @param {HTMLElement[]|NodeList|HTMLElement} containers - Containers
   * @param {Object} options - Options
   */
  constructor(containers = [], options = {}) {
    super(containers, options);

    /**
     * Active keyboard session, or null when no item is picked up.
     * @property session
     * @type {Object|null}
     */
    this.session = null;

    this[onKeyDown] = this[onKeyDown].bind(this);
    this[onDragStop] = this[onDragStop].bind(this);
  }

  /**
   * Attaches keyboard listeners to the document
   */
  attach() {
    document.addEventListener('keydown', this[onKeyDown], true);

    // The Draggable instance back-references this sensor via addSensor. Use
    // the drag lifecycle to release the session when a stop originates from
    // `cancel()`/`destroy()` (which do not go through this sensor's own stop
    // dispatch).
    if (this.draggable && typeof this.draggable.on === 'function') {
      this.draggable.on('drag:stop', this[onDragStop]);
    }
  }

  /**
   * Detaches keyboard listeners from the document
   */
  detach() {
    document.removeEventListener('keydown', this[onKeyDown], true);

    if (this.draggable && typeof this.draggable.off === 'function') {
      this.draggable.off('drag:stop', this[onDragStop]);
    }

    this.session = null;
    this.dragging = false;
  }

  /**
   * Releases the session whenever the owning Draggable drag stops, including
   * re-entrant `cancel()`/`destroy()` calls from a `sortable:sort` listener.
   * @private
   * @param {DragStopEvent} dragEvent
   */
  [onDragStop](dragEvent) {
    if (
      this.session &&
      dragEvent &&
      dragEvent.originalSource === this.session.source
    ) {
      this.session = null;
      this.dragging = false;
    }
  }

  /**
   * Global keydown handler
   * @private
   * @param {KeyboardEvent} event
   */
  [onKeyDown](event) {
    if (event.ctrlKey || event.metaKey || event.altKey) {
      return;
    }

    const direction = getArrowDirection(event);
    const isSpace = SPACE_KEYS.has(event.key) || event.code === 'Space';
    const isEscape = ESCAPE_KEYS.has(event.key) || event.code === 'Escape';

    if (this.session) {
      this[handleSessionKey](event, {isSpace, isEscape, direction});
      return;
    }

    // Without an active session only Space starts a pickup. Arrow keys and all
    // other keys are left untouched so the browser/native behavior (and
    // caret movement in form controls) is preserved.
    if (!isSpace || event.repeat) {
      return;
    }

    if (isEditableTarget(event.target)) {
      return;
    }

    const container = closest(event.target, this.containers);

    if (!container) {
      return;
    }

    const source = closest(event.target, this.options.draggable);

    if (!source || !this.containers.includes(container)) {
      return;
    }

    // Existing handle rule: when a handle selector is configured, activation
    // must originate inside it. Focus directly on the draggable element
    // itself is also a valid pickup target.
    if (
      this.options.handle &&
      event.target &&
      !closest(event.target, this.options.handle) &&
      event.target !== source
    ) {
      return;
    }

    const started = this[startSession]({event, source, container});

    if (started) {
      // Consume the Space activation so it neither scrolls the page nor
      // triggers a native button click on the focused handle.
      event.preventDefault();
    }
  }

  /**
   * Handles keys while a keyboard session is active
   * @private
   * @param {KeyboardEvent} event
   * @param {Object} keys
   */
  [handleSessionKey](event, {isSpace, isEscape, direction}) {
    // Auto-repeated Space/Escape must not pick up again, commit or cancel.
    if (event.repeat && (isSpace || isEscape)) {
      event.preventDefault();
      return;
    }

    if (isSpace) {
      event.preventDefault();
      this[commitSession](event);
      return;
    }

    if (isEscape) {
      event.preventDefault();
      this[cancelSession](event);
      return;
    }

    if (direction) {
      event.preventDefault();
      this[moveCandidate](event, direction);
    }
  }

  /**
   * Starts a keyboard session by dispatching the standard drag start sensor
   * event in keyboard direct mode.
   * @private
   * @param {Object} args
   * @return {Boolean} Whether the pickup was accepted
   */
  [startSession]({event, source, container}) {
    const {clientX, clientY} = getCenter(source);

    const dragStartEvent = new DragStartSensorEvent({
      clientX,
      clientY,
      target: event.target,
      container,
      originalSource: source,
      originalEvent: event,
      keyboard: true,
    });

    this.session = {source, container, handle: event.target};
    this.trigger(container, dragStartEvent);

    if (dragStartEvent.canceled()) {
      this.session = null;
      this.dragging = false;
      return false;
    }

    this.dragging = true;
    return true;
  }

  /**
   * Computes and dispatches one candidate move. The owning Sortable runs the
   * cancelable `sortable:sort` event before touching the DOM and only emits
   * `sortable:sorted` after an accepted move.
   * @private
   * @param {KeyboardEvent} event
   * @param {String} direction - up | down | left | right
   */
  [moveCandidate](event, direction) {
    const session = this.session;

    if (!session) {
      return;
    }

    const source = session.source;

    if (!source || !source.isConnected) {
      this.session = null;
      this.dragging = false;
      return;
    }

    const currentContainer = this.containers.includes(source.parentNode)
      ? source.parentNode
      : closest(source, this.containers);

    if (!currentContainer) {
      this.session = null;
      this.dragging = false;
      return;
    }

    const siblings = this[getDraggableChildren](currentContainer);
    const currentIndex = siblings.indexOf(source);

    if (currentIndex === -1) {
      this.session = null;
      this.dragging = false;
      return;
    }

    let candidate = null;
    let overContainer = currentContainer;

    if (direction === 'up') {
      // Move past the previous direct draggable sibling; stay at the top.
      if (currentIndex === 0) {
        return;
      }
      candidate = siblings[currentIndex - 1];
    } else if (direction === 'down') {
      // Move past the next direct draggable sibling; stay at the bottom.
      if (currentIndex === siblings.length - 1) {
        return;
      }
      candidate = siblings[currentIndex + 1];
    } else {
      const containerIndex = this.containers.indexOf(currentContainer);
      const targetIndex =
        direction === 'left' ? containerIndex - 1 : containerIndex + 1;

      if (
        containerIndex === -1 ||
        targetIndex < 0 ||
        targetIndex >= this.containers.length
      ) {
        // Already at the first/last configured container: keep position.
        return;
      }

      overContainer = this.containers[targetIndex];
      const targetChildren = this[getDraggableChildren](overContainer);
      const logicalIndex = Math.min(currentIndex, targetChildren.length);

      // Insert before the child at the same logical index; when the target is
      // shorter (or empty) the reference is the container itself, which
      // appends the source.
      candidate = targetChildren[logicalIndex] || overContainer;
    }

    const {clientX, clientY} = getCenter(source);

    const dragMoveEvent = new DragMoveSensorEvent({
      clientX,
      clientY,
      target: candidate,
      container: currentContainer,
      overContainer,
      originalSource: source,
      originalEvent: event,
      keyboard: true,
    });

    this.trigger(currentContainer, dragMoveEvent);
  }

  /**
   * Commits the current preview order with a non-cancelled stop.
   * @private
   * @param {KeyboardEvent} event
   */
  [commitSession](event) {
    const session = this.session;

    if (!session) {
      return;
    }

    const source = session.source;
    const container =
      source && source.parentNode ? source.parentNode : session.container;
    const {clientX, clientY} = getCenter(source);

    const dragStopEvent = new DragStopSensorEvent({
      clientX,
      clientY,
      target: session.handle || source,
      container,
      originalSource: source,
      originalEvent: event,
      keyboard: true,
      cancelled: false,
    });

    this.trigger(container, dragStopEvent);

    // The drag:stop emitter callback normally clears the session; clear it
    // here as well for sensor usage without a Draggable back-reference.
    this.session = null;
    this.dragging = false;
  }

  /**
   * Cancels the session. Draggable restores the original node to its start
   * position before emitting the cancelled stop.
   * @private
   * @param {KeyboardEvent} event
   */
  [cancelSession](event) {
    const session = this.session;

    if (!session) {
      return;
    }

    const source = session.source;
    const container =
      source && source.parentNode ? source.parentNode : session.container;
    const {clientX, clientY} = getCenter(source);

    const dragStopEvent = new DragStopSensorEvent({
      clientX,
      clientY,
      target: session.handle || source,
      container,
      originalSource: source,
      originalEvent: event,
      keyboard: true,
      cancelled: true,
    });

    this.trigger(container, dragStopEvent);

    this.session = null;
    this.dragging = false;
  }

  /**
   * Returns the direct draggable children of a container (fixed, non-nested
   * lists only).
   * @private
   * @param {HTMLElement} container
   * @return {HTMLElement[]}
   */
  [getDraggableChildren](container) {
    if (typeof this.options.draggable === 'string') {
      return [...container.querySelectorAll(this.options.draggable)].filter(
        (element) => element.parentNode === container,
      );
    }

    return [...container.children].filter(
      (element) => element.nodeType === Node.ELEMENT_NODE,
    );
  }
}

/**
 * Returns the normalized arrow direction for a keyboard event.
 * @param {KeyboardEvent} event
 * @return {String|null}
 */
function getArrowDirection(event) {
  if (ARROW_KEYS[event.key]) {
    return ARROW_KEYS[event.key];
  }

  switch (event.code) {
    case 'ArrowUp':
      return 'up';
    case 'ArrowDown':
      return 'down';
    case 'ArrowLeft':
      return 'left';
    case 'ArrowRight':
      return 'right';
    default:
      return null;
  }
}

/**
 * Returns true when the key event target is an editable form control or a
 * contenteditable region; keyboard sorting must not start from those.
 * @param {EventTarget|null} target
 * @return {Boolean}
 */
function isEditableTarget(target) {
  if (!target || target.nodeType !== Node.ELEMENT_NODE) {
    return false;
  }

  const element = /** @type {HTMLElement} */ (target);

  if (EDITABLE_TAGS.has(element.tagName)) {
    return true;
  }

  if (element.isContentEditable) {
    return true;
  }

  return Boolean(
    typeof element.closest === 'function' &&
      element.closest('[contenteditable=""], [contenteditable="true"]'),
  );
}

/**
 * Returns the center point of an element's bounding rect (zeros when layout
 * is unavailable, e.g. in DOM-only test environments).
 * @param {HTMLElement|null} element
 * @return {{clientX: Number, clientY: Number}}
 */
function getCenter(element) {
  if (!element || typeof element.getBoundingClientRect !== 'function') {
    return {clientX: 0, clientY: 0};
  }

  const rect = element.getBoundingClientRect();

  return {
    clientX: rect.left + rect.width / 2,
    clientY: rect.top + rect.height / 2,
  };
}
