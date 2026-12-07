import {closest} from 'shared/utils';

import {Announcement, Focusable, Mirror, Scrollable} from './Plugins';
import Emitter from './Emitter';
import {MouseSensor, TouchSensor} from './Sensors';
import {
  DraggableInitializedEvent,
  DraggableDestroyEvent,
} from './DraggableEvent';
import {
  DragStartEvent,
  DragMoveEvent,
  DragOutContainerEvent,
  DragOutEvent,
  DragOverContainerEvent,
  DragOverEvent,
  DragStopEvent,
  DragPressureEvent,
  DragStoppedEvent,
} from './DragEvent';

const onDragStart = Symbol('onDragStart');
const onDragMove = Symbol('onDragMove');
const onDragStop = Symbol('onDragStop');
const onDragPressure = Symbol('onDragPressure');
const onKeyboardMove = Symbol('onKeyboardMove');
const dragStop = Symbol('dragStop');

/**
 * @const {Object} defaultAnnouncements
 * @const {Function} defaultAnnouncements['drag:start']
 * @const {Function} defaultAnnouncements['drag:stop']
 */
const defaultAnnouncements = {
  'drag:start': (event) =>
    `Picked up ${
      event.source.textContent.trim() || event.source.id || 'draggable element'
    }`,
  'drag:stop': (event) =>
    `Released ${
      event.source.textContent.trim() || event.source.id || 'draggable element'
    }`,
};

const defaultClasses = {
  'container:dragging': 'draggable-container--is-dragging',
  'source:dragging': 'draggable-source--is-dragging',
  'source:placed': 'draggable-source--placed',
  'container:placed': 'draggable-container--placed',
  'body:dragging': 'draggable--is-dragging',
  'draggable:over': 'draggable--over',
  'container:over': 'draggable-container--over',
  'source:original': 'draggable--original',
  mirror: 'draggable-mirror',
};

export const defaultOptions = {
  draggable: '.draggable-source',
  handle: null,
  delay: {},
  distance: 0,
  placedTimeout: 800,
  plugins: [],
  sensors: [],
  exclude: {
    plugins: [],
    sensors: [],
  },
};

/**
 * This is the core draggable library that does the heavy lifting
 * @class Draggable
 * @module Draggable
 */
export default class Draggable {
  /**
   * Default plugins draggable uses
   * @static
   * @property {Object} Plugins
   * @property {Announcement} Plugins.Announcement
   * @property {Focusable} Plugins.Focusable
   * @property {Mirror} Plugins.Mirror
   * @property {Scrollable} Plugins.Scrollable
   * @type {Object}
   */
  static Plugins = {Announcement, Focusable, Mirror, Scrollable};

  /**
   * Default sensors draggable uses
   * @static
   * @property {Object} Sensors
   * @property {MouseSensor} Sensors.MouseSensor
   * @property {TouchSensor} Sensors.TouchSensor
   * @type {Object}
   */
  static Sensors = {MouseSensor, TouchSensor};

  /**
   * Draggable constructor.
   * @constructs Draggable
   * @param {HTMLElement[]|NodeList|HTMLElement} containers - Draggable containers
   * @param {Object} options - Options for draggable
   */
  constructor(containers = [document.body], options = {}) {
    /**
     * Draggable containers
     * @property containers
     * @type {HTMLElement[]}
     */
    if (containers instanceof NodeList || containers instanceof Array) {
      this.containers = [...containers];
    } else if (containers instanceof HTMLElement) {
      this.containers = [containers];
    } else {
      throw new Error(
        'Draggable containers are expected to be of type `NodeList`, `HTMLElement[]` or `HTMLElement`',
      );
    }

    this.options = {
      ...defaultOptions,
      ...options,
      classes: {
        ...defaultClasses,
        ...(options.classes || {}),
      },
      announcements: {
        ...defaultAnnouncements,
        ...(options.announcements || {}),
      },
      exclude: {
        plugins: (options.exclude && options.exclude.plugins) || [],
        sensors: (options.exclude && options.exclude.sensors) || [],
      },
    };

    /**
     * Draggables event emitter
     * @property emitter
     * @type {Emitter}
     */
    this.emitter = new Emitter();

    /**
     * Current drag state
     * @property dragging
     * @type {Boolean}
     */
    this.dragging = false;

    /**
     * Whether the active drag is driven by the KeyboardSensor. Keyboard
     * sessions move the original node directly (no clone preview).
     * @property keyboardDrag
     * @type {Boolean}
     */
    this.keyboardDrag = false;

    /**
     * Snapshot of the keyboard session start position used to roll back
     * cancellations.
     * @property keyboardStart
     * @type {Object|null}
     */
    this.keyboardStart = null;

    /**
     * Active plugins
     * @property plugins
     * @type {Plugin[]}
     */
    this.plugins = [];

    /**
     * Active sensors
     * @property sensors
     * @type {Sensor[]}
     */
    this.sensors = [];

    this[onDragStart] = this[onDragStart].bind(this);
    this[onDragMove] = this[onDragMove].bind(this);
    this[onDragStop] = this[onDragStop].bind(this);
    this[onDragPressure] = this[onDragPressure].bind(this);
    this[onKeyboardMove] = this[onKeyboardMove].bind(this);
    this[dragStop] = this[dragStop].bind(this);

    document.addEventListener('drag:start', this[onDragStart], true);
    document.addEventListener('drag:move', this[onDragMove], true);
    document.addEventListener('drag:stop', this[onDragStop], true);
    document.addEventListener('drag:pressure', this[onDragPressure], true);

    const defaultPlugins = Object.values(Draggable.Plugins).filter(
      (Plugin) => !this.options.exclude.plugins.includes(Plugin),
    );
    const defaultSensors = Object.values(Draggable.Sensors).filter(
      (sensor) => !this.options.exclude.sensors.includes(sensor),
    );

    this.addPlugin(...[...defaultPlugins, ...this.options.plugins]);
    this.addSensor(...[...defaultSensors, ...this.options.sensors]);

    const draggableInitializedEvent = new DraggableInitializedEvent({
      draggable: this,
    });

    this.on('mirror:created', ({mirror}) => (this.mirror = mirror));
    this.on('mirror:destroy', () => (this.mirror = null));

    this.trigger(draggableInitializedEvent);
  }

  /**
   * Destroys Draggable instance. This removes all internal event listeners and
   * deactivates sensors and plugins
   */
  destroy() {
    // A keyboard session owns a live (non-cloned) node and must be rolled
    // back and released before the instance and its sensors are torn down.
    if (this.keyboardDrag) {
      this.cancel();
    }

    document.removeEventListener('drag:start', this[onDragStart], true);
    document.removeEventListener('drag:move', this[onDragMove], true);
    document.removeEventListener('drag:stop', this[onDragStop], true);
    document.removeEventListener('drag:pressure', this[onDragPressure], true);

    const draggableDestroyEvent = new DraggableDestroyEvent({
      draggable: this,
    });

    this.trigger(draggableDestroyEvent);

    this.removePlugin(...this.plugins.map((plugin) => plugin.constructor));
    this.removeSensor(...this.sensors.map((sensor) => sensor.constructor));
  }

  /**
   * Adds plugin to this draggable instance. This will end up calling the attach method of the plugin
   * @param {...typeof Plugin} plugins - Plugins that you want attached to draggable
   * @return {Draggable}
   * @example draggable.addPlugin(CustomA11yPlugin, CustomMirrorPlugin)
   */
  addPlugin(...plugins) {
    const activePlugins = plugins.map((Plugin) => new Plugin(this));

    activePlugins.forEach((plugin) => plugin.attach());
    this.plugins = [...this.plugins, ...activePlugins];

    return this;
  }

  /**
   * Removes plugins that are already attached to this draggable instance. This will end up calling
   * the detach method of the plugin
   * @param {...typeof Plugin} plugins - Plugins that you want detached from draggable
   * @return {Draggable}
   * @example draggable.removePlugin(MirrorPlugin, CustomMirrorPlugin)
   */
  removePlugin(...plugins) {
    const removedPlugins = this.plugins.filter((plugin) =>
      plugins.includes(plugin.constructor),
    );

    removedPlugins.forEach((plugin) => plugin.detach());
    this.plugins = this.plugins.filter(
      (plugin) => !plugins.includes(plugin.constructor),
    );

    return this;
  }

  /**
   * Adds sensors to this draggable instance. This will end up calling the attach method of the sensor
   * @param {...typeof Sensor} sensors - Sensors that you want attached to draggable
   * @return {Draggable}
   * @example draggable.addSensor(ForceTouchSensor, CustomSensor)
   */
  addSensor(...sensors) {
    const activeSensors = sensors.map((Sensor) => {
      const sensor = new Sensor(this.containers, this.options);
      // Give sensors that need to observe the drag lifecycle (e.g.
      // KeyboardSensor session cleanup) a reference to their Draggable.
      sensor.draggable = this;
      return sensor;
    });

    activeSensors.forEach((sensor) => sensor.attach());
    this.sensors = [...this.sensors, ...activeSensors];

    return this;
  }

  /**
   * Removes sensors that are already attached to this draggable instance. This will end up calling
   * the detach method of the sensor
   * @param {...typeof Sensor} sensors - Sensors that you want attached to draggable
   * @return {Draggable}
   * @example draggable.removeSensor(TouchSensor, DragSensor)
   */
  removeSensor(...sensors) {
    const removedSensors = this.sensors.filter((sensor) =>
      sensors.includes(sensor.constructor),
    );

    removedSensors.forEach((sensor) => sensor.detach());
    this.sensors = this.sensors.filter(
      (sensor) => !sensors.includes(sensor.constructor),
    );

    return this;
  }

  /**
   * Adds container to this draggable instance
   * @param {...HTMLElement} containers - Containers you want to add to draggable
   * @return {Draggable}
   * @example draggable.addContainer(document.body)
   */
  addContainer(...containers) {
    this.containers = [...this.containers, ...containers];
    this.sensors.forEach((sensor) => sensor.addContainer(...containers));
    return this;
  }

  /**
   * Removes container from this draggable instance
   * @param {...HTMLElement} containers - Containers you want to remove from draggable
   * @return {Draggable}
   * @example draggable.removeContainer(document.body)
   */
  removeContainer(...containers) {
    this.containers = this.containers.filter(
      (container) => !containers.includes(container),
    );
    this.sensors.forEach((sensor) => sensor.removeContainer(...containers));
    return this;
  }

  /**
   * Adds listener for draggable events
   * @param {String} type - Event name
   * @param {...Function} callbacks - Event callbacks
   * @return {Draggable}
   * @example draggable.on('drag:start', (dragEvent) => dragEvent.cancel());
   */
  on(type, ...callbacks) {
    this.emitter.on(type, ...callbacks);
    return this;
  }

  /**
   * Removes listener from draggable
   * @param {String} type - Event name
   * @param {Function} callback - Event callback
   * @return {Draggable}
   * @example draggable.off('drag:start', handlerFunction);
   */
  off(type, callback) {
    this.emitter.off(type, callback);
    return this;
  }

  /**
   * Triggers draggable event
   * @param {AbstractEvent} event - Event instance
   * @return {Draggable}
   * @example draggable.trigger(event);
   */
  trigger(event) {
    this.emitter.trigger(event);
    return this;
  }

  /**
   * Returns class name for class identifier
   * @param {String} name - Name of class identifier
   * @return {String|null}
   */
  getClassNameFor(name) {
    return this.getClassNamesFor(name)[0];
  }

  /**
   * Returns class names for class identifier
   * @return {String[]}
   */
  getClassNamesFor(name) {
    const classNames = this.options.classes[name];

    if (classNames instanceof Array) {
      return classNames;
    } else if (typeof classNames === 'string' || classNames instanceof String) {
      return [classNames];
    } else {
      return [];
    }
  }

  /**
   * Returns true if this draggable instance is currently dragging
   * @return {Boolean}
   */
  isDragging() {
    return Boolean(this.dragging);
  }

  /**
   * Returns all draggable elements
   * @return {HTMLElement[]}
   */
  getDraggableElements() {
    return this.containers.reduce((current, container) => {
      return [...current, ...this.getDraggableElementsForContainer(container)];
    }, []);
  }

  /**
   * Returns draggable elements for a given container, excluding the mirror and
   * original source element if present
   * @param {HTMLElement} container
   * @return {HTMLElement[]}
   */
  getDraggableElementsForContainer(container) {
    const allDraggableElements = container.querySelectorAll(
      this.options.draggable,
    );

    // Keyboard direct mode drags the original node itself; keep it in the
    // returned element list instead of filtering it out as the hidden original.
    const directSource = this.source === this.originalSource;

    return [...allDraggableElements].filter((childElement) => {
      return (
        childElement !== this.mirror &&
        (directSource || childElement !== this.originalSource)
      );
    });
  }

  /**
   * Cancel dragging immediately. For keyboard sessions this rolls the
   * original node back to its start position and reports a cancelled stop.
   */
  cancel() {
    this[dragStop](null, {cancelled: true});
  }

  /**
   * Drag start handler
   * @private
   * @param {Event} event - DOM Drag event
   */
  [onDragStart](event) {
    const sensorEvent = getSensorEvent(event);
    const {target, container, originalSource} = sensorEvent;
    const isKeyboard = Boolean(sensorEvent.keyboard);

    if (!this.containers.includes(container)) {
      return;
    }

    if (
      this.options.handle &&
      target &&
      !closest(target, this.options.handle) &&
      // Keyboard activation may start from the draggable element itself,
      // even when a handle selector is configured.
      !(isKeyboard && target === originalSource)
    ) {
      sensorEvent.cancel();
      return;
    }

    this.originalSource = originalSource;
    this.sourceContainer = container;
    this.keyboardDrag = isKeyboard;

    if (this.lastPlacedSource && this.lastPlacedContainer) {
      clearTimeout(this.placedTimeoutID);
      this.lastPlacedSource.classList.remove(
        ...this.getClassNamesFor('source:placed'),
      );
      this.lastPlacedContainer.classList.remove(
        ...this.getClassNamesFor('container:placed'),
      );
    }

    if (isKeyboard) {
      // Keyboard sessions manipulate the original node directly. There is no
      // clone preview and the original is never hidden, so the focused handle
      // (listeners, form values and node identity) stays in place and keeps
      // focus for the whole session.
      this.source = this.originalSource;
      this.keyboardStart = {
        container,
        anchor: this.originalSource.nextElementSibling || null,
      };
    } else {
      this.source = this.originalSource.cloneNode(true);
      this.originalSource.parentNode.insertBefore(
        this.source,
        this.originalSource,
      );
      this.originalSource.style.display = 'none';
    }

    const dragStartEvent = new DragStartEvent({
      source: this.source,
      originalSource: this.originalSource,
      sourceContainer: container,
      sensorEvent,
    });

    this.trigger(dragStartEvent);

    this.dragging = !dragStartEvent.canceled();

    if (dragStartEvent.canceled()) {
      if (isKeyboard) {
        this.keyboardDrag = false;
        this.keyboardStart = null;
        // Let the KeyboardSensor observe that pickup was rejected.
        sensorEvent.cancel();
      } else {
        this.source.remove();
        this.originalSource.style.display = null;
      }
      return;
    }

    if (!isKeyboard) {
      this.originalSource.classList.add(
        ...this.getClassNamesFor('source:original'),
      );
    }
    this.source.classList.add(...this.getClassNamesFor('source:dragging'));
    this.sourceContainer.classList.add(
      ...this.getClassNamesFor('container:dragging'),
    );
    document.body.classList.add(...this.getClassNamesFor('body:dragging'));
    applyUserSelect(document.body, 'none');

    if (!isKeyboard) {
      requestAnimationFrame(() => {
        const oldSensorEvent = getSensorEvent(event);
        const newSensorEvent = oldSensorEvent.clone({target: this.source});

        this[onDragMove]({
          ...event,
          detail: newSensorEvent,
        });
      });
    }
  }

  /**
   * Drag move handler
   * @private
   * @param {Event} event - DOM Drag event
   */
  [onDragMove](event) {
    if (!this.dragging) {
      return;
    }

    const sensorEvent = getSensorEvent(event);
    const {container} = sensorEvent;
    let target = sensorEvent.target;

    const dragMoveEvent = new DragMoveEvent({
      source: this.source,
      originalSource: this.originalSource,
      sourceContainer: container,
      sensorEvent,
    });

    this.trigger(dragMoveEvent);

    if (dragMoveEvent.canceled()) {
      sensorEvent.cancel();
    }

    if (sensorEvent.keyboard) {
      this[onKeyboardMove](sensorEvent);
      return;
    }

    target = closest(target, this.options.draggable);
    const withinCorrectContainer = closest(sensorEvent.target, this.containers);
    const overContainer = sensorEvent.overContainer || withinCorrectContainer;
    const isLeavingContainer =
      this.currentOverContainer && overContainer !== this.currentOverContainer;
    const isLeavingDraggable = this.currentOver && target !== this.currentOver;
    const isOverContainer =
      overContainer && this.currentOverContainer !== overContainer;
    const isOverDraggable =
      withinCorrectContainer && target && this.currentOver !== target;

    if (isLeavingDraggable) {
      const dragOutEvent = new DragOutEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: container,
        sensorEvent,
        over: this.currentOver,
        overContainer: this.currentOverContainer,
      });

      this.currentOver.classList.remove(
        ...this.getClassNamesFor('draggable:over'),
      );
      this.currentOver = null;

      this.trigger(dragOutEvent);
    }

    if (isLeavingContainer) {
      const dragOutContainerEvent = new DragOutContainerEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: container,
        sensorEvent,
        overContainer: this.currentOverContainer,
      });

      this.currentOverContainer.classList.remove(
        ...this.getClassNamesFor('container:over'),
      );
      this.currentOverContainer = null;

      this.trigger(dragOutContainerEvent);
    }

    if (isOverContainer) {
      overContainer.classList.add(...this.getClassNamesFor('container:over'));

      const dragOverContainerEvent = new DragOverContainerEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: container,
        sensorEvent,
        overContainer,
      });

      this.currentOverContainer = overContainer;

      this.trigger(dragOverContainerEvent);
    }

    if (isOverDraggable) {
      target.classList.add(...this.getClassNamesFor('draggable:over'));

      const dragOverEvent = new DragOverEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: container,
        sensorEvent,
        overContainer,
        over: target,
      });

      this.currentOver = target;

      this.trigger(dragOverEvent);
    }
  }

  /**
   * Keyboard move handler. Unlike pointer moves, every key press is an
   * explicit candidate, so the over event is emitted once per candidate
   * without the pointer-state deduplication. Sortable's existing
   * `sortable:sort` -> move -> `sortable:sorted` pipeline still runs.
   * @private
   * @param {SensorEvent} sensorEvent
   */
  [onKeyboardMove](sensorEvent) {
    if (!this.dragging || !this.keyboardDrag) {
      return;
    }

    const target = closest(sensorEvent.target, this.options.draggable);
    const overContainer =
      sensorEvent.overContainer ||
      closest(sensorEvent.target, this.containers) ||
      this.sourceContainer;

    if (this.currentOver && this.currentOver !== target) {
      const dragOutEvent = new DragOutEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: this.sourceContainer,
        sensorEvent,
        over: this.currentOver,
        overContainer: this.currentOverContainer,
      });

      this.currentOver.classList.remove(
        ...this.getClassNamesFor('draggable:over'),
      );
      this.currentOver = null;

      this.trigger(dragOutEvent);
    }

    if (
      this.currentOverContainer &&
      overContainer &&
      this.currentOverContainer !== overContainer
    ) {
      const dragOutContainerEvent = new DragOutContainerEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: this.sourceContainer,
        sensorEvent,
        overContainer: this.currentOverContainer,
      });

      this.currentOverContainer.classList.remove(
        ...this.getClassNamesFor('container:over'),
      );
      this.currentOverContainer = null;

      this.trigger(dragOutContainerEvent);
    }

    if (target && this.containers.includes(closest(target, this.containers))) {
      target.classList.add(...this.getClassNamesFor('draggable:over'));

      const dragOverEvent = new DragOverEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: this.sourceContainer,
        sensorEvent,
        overContainer,
        over: target,
      });

      this.currentOver = target;
      this.currentOverContainer = overContainer;

      this.trigger(dragOverEvent);
      return;
    }

    if (overContainer && this.containers.includes(overContainer)) {
      overContainer.classList.add(
        ...this.getClassNamesFor('container:over'),
      );

      const dragOverContainerEvent = new DragOverContainerEvent({
        source: this.source,
        originalSource: this.originalSource,
        sourceContainer: this.sourceContainer,
        sensorEvent,
        overContainer,
      });

      this.currentOverContainer = overContainer;

      this.trigger(dragOverContainerEvent);
    }
  }

  /**
   * Drag stop handler
   * @private
   * @param {Event} event - DOM Drag event
   * @param {Object} [options]
   * @param {Boolean} [options.cancelled] - Explicit cancellation intent
   *        (used by `cancel()` and `destroy()` for keyboard sessions)
   */
  [dragStop](event, options = {}) {
    if (!this.dragging) {
      return;
    }

    this.dragging = false;

    const sensorEvent = event ? getSensorEvent(event) : null;
    const keyboardStop = this.keyboardDrag === true;
    const cancelled =
      keyboardStop &&
      (options.cancelled === true || sensorEvent?.cancelled === true);

    // Keyboard cancellations restore the original node to its start container
    // and sibling position BEFORE the stop events fire, so `sortable:stop`
    // reports the restored container and index.
    if (keyboardStop && cancelled && this.keyboardStart) {
      const {container: startContainer, anchor} = this.keyboardStart;
      const source = this.source;

      if (source && startContainer) {
        if (anchor && anchor.parentNode === startContainer) {
          startContainer.insertBefore(source, anchor);
        } else {
          startContainer.appendChild(source);
        }
      }
    }

    const dragStopEvent = new DragStopEvent({
      source: this.source,
      originalSource: this.originalSource,
      sensorEvent: event ? event.sensorEvent : null,
      sourceContainer: this.sourceContainer,
      cancelled,
    });

    this.trigger(dragStopEvent);

    if (keyboardStop) {
      this.finalizeKeyboardDrag(dragStopEvent, sensorEvent);
      return;
    }

    if (!dragStopEvent.canceled())
      this.source.parentNode.insertBefore(this.originalSource, this.source);
    this.source.remove();
    this.originalSource.style.display = '';

    this.source.classList.remove(...this.getClassNamesFor('source:dragging'));
    this.originalSource.classList.remove(
      ...this.getClassNamesFor('source:original'),
    );
    this.originalSource.classList.add(
      ...this.getClassNamesFor('source:placed'),
    );
    this.sourceContainer.classList.add(
      ...this.getClassNamesFor('container:placed'),
    );
    this.sourceContainer.classList.remove(
      ...this.getClassNamesFor('container:dragging'),
    );
    document.body.classList.remove(...this.getClassNamesFor('body:dragging'));
    applyUserSelect(document.body, '');

    if (this.currentOver) {
      this.currentOver.classList.remove(
        ...this.getClassNamesFor('draggable:over'),
      );
    }

    if (this.currentOverContainer) {
      this.currentOverContainer.classList.remove(
        ...this.getClassNamesFor('container:over'),
      );
    }

    this.lastPlacedSource = this.originalSource;
    this.lastPlacedContainer = this.sourceContainer;

    this.placedTimeoutID = setTimeout(() => {
      if (this.lastPlacedSource) {
        this.lastPlacedSource.classList.remove(
          ...this.getClassNamesFor('source:placed'),
        );
      }

      if (this.lastPlacedContainer) {
        this.lastPlacedContainer.classList.remove(
          ...this.getClassNamesFor('container:placed'),
        );
      }

      this.lastPlacedSource = null;
      this.lastPlacedContainer = null;
    }, this.options.placedTimeout);

    const dragStoppedEvent = new DragStoppedEvent({
      source: this.source,
      originalSource: this.originalSource,
      sensorEvent: event ? event.sensorEvent : null,
      sourceContainer: this.sourceContainer,
    });

    this.trigger(dragStoppedEvent);

    this.source = null;
    this.originalSource = null;
    this.currentOverContainer = null;
    this.currentOver = null;
    this.sourceContainer = null;
  }

  /**
   * Cleans up a keyboard session. The dragged node IS the original source, so
   * there is no clone to reinsert or remove and the node stays in its preview
   * (committed) or restored (cancelled) position with its focus intact.
   * @private
   * @param {DragStopEvent} dragStopEvent
   * @param {SensorEvent|null} sensorEvent
   */
  finalizeKeyboardDrag(dragStopEvent, sensorEvent) {
    this.source.classList.remove(...this.getClassNamesFor('source:dragging'));
    this.originalSource.classList.remove(
      ...this.getClassNamesFor('source:original'),
    );
    this.originalSource.classList.add(
      ...this.getClassNamesFor('source:placed'),
    );

    if (this.sourceContainer) {
      this.sourceContainer.classList.add(
        ...this.getClassNamesFor('container:placed'),
      );
      this.sourceContainer.classList.remove(
        ...this.getClassNamesFor('container:dragging'),
      );
    }

    document.body.classList.remove(...this.getClassNamesFor('body:dragging'));
    applyUserSelect(document.body, '');

    if (this.currentOver) {
      this.currentOver.classList.remove(
        ...this.getClassNamesFor('draggable:over'),
      );
    }

    if (this.currentOverContainer) {
      this.currentOverContainer.classList.remove(
        ...this.getClassNamesFor('container:over'),
      );
    }

    this.lastPlacedSource = this.originalSource;
    this.lastPlacedContainer = this.sourceContainer;

    this.placedTimeoutID = setTimeout(() => {
      if (this.lastPlacedSource) {
        this.lastPlacedSource.classList.remove(
          ...this.getClassNamesFor('source:placed'),
        );
      }

      if (this.lastPlacedContainer) {
        this.lastPlacedContainer.classList.remove(
          ...this.getClassNamesFor('container:placed'),
        );
      }

      this.lastPlacedSource = null;
      this.lastPlacedContainer = null;
    }, this.options.placedTimeout);

    const dragStoppedEvent = new DragStoppedEvent({
      source: dragStopEvent.source,
      originalSource: dragStopEvent.originalSource,
      sensorEvent,
      sourceContainer: this.sourceContainer,
    });

    this.trigger(dragStoppedEvent);

    this.source = null;
    this.originalSource = null;
    this.currentOverContainer = null;
    this.currentOver = null;
    this.sourceContainer = null;
    this.keyboardDrag = false;
    this.keyboardStart = null;
  }

  /**
   * Drag stop handler
   */
  [onDragStop](event) {
    this[dragStop](event);
  }

  /**
   * Drag pressure handler
   * @private
   * @param {Event} event - DOM Drag event
   */
  [onDragPressure](event) {
    if (!this.dragging) {
      return;
    }

    const sensorEvent = getSensorEvent(event);
    const source =
      this.source ||
      closest(sensorEvent.originalEvent.target, this.options.draggable);

    const dragPressureEvent = new DragPressureEvent({
      sensorEvent,
      source,
      pressure: sensorEvent.pressure,
    });

    this.trigger(dragPressureEvent);
  }
}

function getSensorEvent(event) {
  return event.detail;
}

function applyUserSelect(element, value) {
  element.style.webkitUserSelect = value;
  element.style.mozUserSelect = value;
  element.style.msUserSelect = value;
  element.style.oUserSelect = value;
  element.style.userSelect = value;
}
