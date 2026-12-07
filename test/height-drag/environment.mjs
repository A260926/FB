// Minimal DOM environment for exercising the real `AnimateHeight` component.
//
// jsdom doesn't implement layout, `PointerEvent`, pointer capture or
// `ResizeObserver`, so this module adds just enough of them on top. Element
// geometry is provided by tests through `setGeometry`, which lets tests
// simulate content resizing and an in-flight CSS height transition.

import { JSDOM } from 'jsdom';

const GEOMETRY = new WeakMap();

export function setGeometry(element, geometry) {
  if (!element) {
    throw new Error('setGeometry needs an element');
  }

  GEOMETRY.set(element, { ...(GEOMETRY.get(element) || {}), ...geometry });
}

export function clearGeometry(element) {
  GEOMETRY.delete(element);
}

function naturalHeight(element) {
  const geometry = GEOMETRY.get(element);

  if (geometry && typeof geometry.height === 'number') {
    return geometry.height;
  }

  const natural = element.getAttribute?.('data-natural-height');

  if (natural) {
    return parseFloat(natural);
  }

  return 0;
}

// Mirrors a browser closely enough for the component: an explicit inline
// height clips the element, everything else reports its natural size.
function layoutHeight(element) {
  // Elements with `display: none` take part in no layout at all.
  if (element.style.display === 'none') {
    return 0;
  }

  const inlineHeight = element.style.height;

  if (inlineHeight && inlineHeight !== 'auto') {
    const parsed = parseFloat(inlineHeight);

    if (!isNaN(parsed)) {
      return parsed;
    }
  }

  return naturalHeight(element);
}

export function createEnvironment() {
  const dom = new JSDOM(
    '<!doctype html><html><body><div id="root"></div></body></html>',
    { pretendToBeVisual: true },
  );

  const { window } = dom;
  const { document } = window;

  class TestResizeObserver {
    constructor(callback) {
      this.callback = callback;
      this.targets = new Set();
      TestResizeObserver.instances.add(this);
    }

    observe(target) {
      this.targets.add(target);
    }

    unobserve(target) {
      this.targets.delete(target);
    }

    disconnect() {
      this.targets.clear();
      TestResizeObserver.instances.delete(this);
    }

    static trigger(target) {
      TestResizeObserver.instances.forEach((instance) => {
        if (instance.targets.has(target)) {
          instance.callback(
            [...instance.targets].map((observed) => ({ target: observed })),
            instance,
          );
        }
      });
    }

    static reset() {
      TestResizeObserver.instances = new Set();
    }
  }

  TestResizeObserver.instances = new Set();

  class TestPointerEvent extends window.Event {
    constructor(type, init = {}) {
      super(type, { bubbles: true, cancelable: true, ...init });
      this.pointerId = init.pointerId === undefined ? 1 : init.pointerId;
      this.pointerType = init.pointerType || 'mouse';
      this.isPrimary = init.isPrimary === undefined ? true : init.isPrimary;
      this.button = init.button === undefined ? 0 : init.button;
      this.buttons = init.buttons === undefined ? 1 : init.buttons;
      this.clientX = init.clientX || 0;
      this.clientY = init.clientY || 0;
      this.ctrlKey = init.ctrlKey || false;
    }
  }

  window.ResizeObserver = TestResizeObserver;
  window.PointerEvent = TestPointerEvent;

  Object.defineProperty(window.HTMLElement.prototype, 'offsetHeight', {
    configurable: true,
    get() {
      return layoutHeight(this);
    },
  });

  Object.defineProperty(window.HTMLElement.prototype, 'clientHeight', {
    configurable: true,
    get() {
      return layoutHeight(this);
    },
  });

  Object.defineProperty(window.HTMLElement.prototype, 'offsetWidth', {
    configurable: true,
    get() {
      const geometry = GEOMETRY.get(this);
      return geometry && typeof geometry.width === 'number' ? geometry.width : 0;
    },
  });

  window.HTMLElement.prototype.getBoundingClientRect = function getBoundingClientRect() {
    const geometry = GEOMETRY.get(this) || {};
    // `visibleHeight` simulates the painted height of an element while a CSS
    // transition is still in flight (inline style already holds the target).
    const height =
      typeof geometry.visibleHeight === 'number' ? geometry.visibleHeight : layoutHeight(this);
    const width = typeof geometry.width === 'number' ? geometry.width : 0;

    return {
      x: 0,
      y: 0,
      top: 0,
      left: 0,
      width,
      height,
      right: width,
      bottom: height,
      toJSON() {
        return { width, height };
      },
    };
  };

  // Pointer capture is a no-op, but must exist and must not throw.
  const capturedBy = new WeakMap();

  window.Element.prototype.setPointerCapture = function setPointerCapture(pointerId) {
    capturedBy.set(this, pointerId);
  };

  window.Element.prototype.releasePointerCapture = function releasePointerCapture(pointerId) {
    if (capturedBy.get(this) === pointerId) {
      capturedBy.delete(this);
    }
  };

  window.Element.prototype.hasPointerCapture = function hasPointerCapture(pointerId) {
    return capturedBy.get(this) === pointerId;
  };

  window.matchMedia = () => ({
    matches: false,
    media: '',
    onchange: null,
    addListener() {},
    removeListener() {},
    addEventListener() {},
    removeEventListener() {},
    dispatchEvent() {
      return false;
    },
  });

  const firePointer = (target, type, init = {}) => {
    const event = new TestPointerEvent(type, { pointerId: 1, ...init });
    target.dispatchEvent(event);
    return event;
  };

  return {
    dom,
    window,
    document,
    root: document.getElementById('root'),
    ResizeObserver: TestResizeObserver,
    PointerEvent: TestPointerEvent,
    firePointer,
    pointerIdOf(element) {
      return capturedBy.get(element);
    },
    destroy() {
      TestResizeObserver.reset();
      dom.window.close();
    },
  };
}

export function installGlobals(environment) {
  const names = [
    'window',
    'document',
    'navigator',
    'HTMLElement',
    'Element',
    'Node',
    'Event',
    'CustomEvent',
    'KeyboardEvent',
    'PointerEvent',
    'ResizeObserver',
    'requestAnimationFrame',
    'cancelAnimationFrame',
    'getComputedStyle',
  ];

  names.forEach((name) => {
    const value = environment.window[name];
    const resolved =
      typeof value === 'function' &&
      (name === 'getComputedStyle' || name.startsWith('requestAnimationFrame'))
        ? value.bind(environment.window)
        : value;

    Object.defineProperty(globalThis, name, {
      configurable: true,
      writable: true,
      value: resolved,
    });
  });
}

export function uninstallGlobals() {
  [
    'window',
    'document',
    'navigator',
    'HTMLElement',
    'Element',
    'Node',
    'Event',
    'CustomEvent',
    'KeyboardEvent',
    'PointerEvent',
    'ResizeObserver',
    'requestAnimationFrame',
    'cancelAnimationFrame',
    'getComputedStyle',
  ].forEach((key) => {
    delete globalThis[key];
  });
}
