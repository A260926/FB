import AbstractEvent from 'shared/AbstractEvent';

interface SensorEventData {
  clientX: number;
  clientY: number;
  target: HTMLElement;
  container: HTMLElement;
  originalSource: HTMLElement;
  originalEvent?: Event;
  pressure?: number;
  /**
   * True when the event is driven by the KeyboardSensor. Keyboard sessions
   * manipulate the original source node directly instead of a clone preview.
   */
  keyboard?: boolean;
  /**
   * True when a keyboard stop represents a cancellation (Escape or an explicit
   * cancel/destroy during a keyboard session) rather than a commit.
   */
  cancelled?: boolean;
  /**
   * Explicit destination container for a keyboard cross-container move.
   */
  overContainer?: HTMLElement;
}

/**
 * Base sensor event
 * @class SensorEvent
 * @module SensorEvent
 * @extends AbstractEvent
 */
export class SensorEvent extends AbstractEvent<SensorEventData> {
  /**
   * Original browser event that triggered a sensor
   * @property originalEvent
   * @type {Event}
   * @readonly
   */
  get originalEvent() {
    return this.data.originalEvent;
  }

  /**
   * Normalized clientX for both touch and mouse events
   * @property clientX
   * @type {Number}
   * @readonly
   */
  get clientX() {
    return this.data.clientX;
  }

  /**
   * Normalized clientY for both touch and mouse events
   * @property clientY
   * @type {Number}
   * @readonly
   */
  get clientY() {
    return this.data.clientY;
  }

  /**
   * Normalized target for both touch and mouse events
   * Returns the element that is behind cursor or touch pointer
   * @property target
   * @type {HTMLElement}
   * @readonly
   */
  get target() {
    return this.data.target;
  }

  /**
   * Container that initiated the sensor
   * @property container
   * @type {HTMLElement}
   * @readonly
   */
  get container() {
    return this.data.container;
  }

  /**
   * Draggables original source element
   * @property originalSource
   * @type {HTMLElement}
   * @readonly
   */
  get originalSource() {
    return this.data.originalSource;
  }

  /**
   * Trackpad pressure
   * @property pressure
   * @type {Number}
   * @readonly
   */
  get pressure() {
    return this.data.pressure;
  }

  /**
   * Whether this sensor event originates from a keyboard session
   * @property keyboard
   * @type {Boolean}
   * @readonly
   */
  get keyboard() {
    return Boolean(this.data.keyboard);
  }

  /**
   * Whether this keyboard stop event is a cancellation
   * @property cancelled
   * @type {Boolean}
   * @readonly
   */
  get cancelled() {
    return Boolean(this.data.cancelled);
  }

  /**
   * Explicit over container for keyboard cross-container moves
   * @property overContainer
   * @type {HTMLElement}
   * @readonly
   */
  get overContainer() {
    return this.data.overContainer;
  }
}

/**
 * Drag start sensor event
 * @class DragStartSensorEvent
 * @module DragStartSensorEvent
 * @extends SensorEvent
 */
export class DragStartSensorEvent extends SensorEvent {
  static type = 'drag:start';
}

/**
 * Drag move sensor event
 * @class DragMoveSensorEvent
 * @module DragMoveSensorEvent
 * @extends SensorEvent
 */
export class DragMoveSensorEvent extends SensorEvent {
  static type = 'drag:move';
}

/**
 * Drag stop sensor event
 * @class DragStopSensorEvent
 * @module DragStopSensorEvent
 * @extends SensorEvent
 */
export class DragStopSensorEvent extends SensorEvent {
  static type = 'drag:stop';
}

/**
 * Drag pressure sensor event
 * @class DragPressureSensorEvent
 * @module DragPressureSensorEvent
 * @extends SensorEvent
 */
export class DragPressureSensorEvent extends SensorEvent {
  static type = 'drag:pressure';
}
