// Test-side layout + transition stub.
//
// jsdom does not lay elements out or run CSS transitions, so offsetHeight and
// getBoundingClientRect are always 0 and heights change instantly. The height
// drag tests need pixel heights and a running transition to verify:
//
// - the preview starts from the visible height during an unfinished transition,
// - the preview math (start height, content upper bound, content shrinking).
//
// This mixin emulates just enough of the layout model the component relies on:
//
// - An explicit `style.height` in px is the element's target height.
// - Percentage heights resolve against the closest parent with a height.
// - Elements without an explicit height sum the heights of their children
//   (plus numeric vertical padding), which models normal block flow.
// - `display: none` measures as 0.
// - When `style.transition` animates `height`, the rendered height (used by
//   both offsetHeight and getBoundingClientRect) follows the parsed duration,
//   delay and easing. This is what lets a test sample a half-finished
//   transition exactly the way a real browser presents it.
//
// Tests give their content explicit pixel heights and use simple transitions,
// so this is enough.

const { JSDOM } = require('jsdom');

const states = new WeakMap();

function parsePx(value) {
  if (!value || value === 'auto') {
    return null;
  }

  if (value.endsWith('%')) {
    const percent = parseFloat(value) / 100;
    return isFinite(percent) ? { percent } : null;
  }

  const number = parseFloat(value);
  return isFinite(number) ? number : null;
}

function computeStaticHeight(element, depth = 0) {
  if (!element || element.nodeType !== 1) {
    return 0;
  }

  if (depth > 50) {
    return 0;
  }

  const style = element.style;

  if (style && style.display === 'none') {
    return 0;
  }

  const own = style ? parsePx(style.height) : null;

  if (own !== null) {
    if (typeof own === 'object') {
      let parent = element.parentElement;
      while (parent) {
        const parentHeight = computeStaticHeight(parent, depth + 1);
        if (parentHeight > 0) {
          return parentHeight * own.percent;
        }
        parent = parent.parentElement;
      }
      return 0;
    }

    return own;
  }

  let total = 0;

  for (const child of Array.from(element.children)) {
    total += computeStaticHeight(child, depth + 1);
  }

  if (style) {
    const paddingTop = parseFloat(style.paddingTop);
    const paddingBottom = parseFloat(style.paddingBottom);
    total += (isFinite(paddingTop) ? paddingTop : 0) + (isFinite(paddingBottom) ? paddingBottom : 0);
  }

  return total;
}

// ------------------ Easing

function cubicBezier(x1, y1, x2, y2) {
  const sample = (t1, t2) => {
    // Solve for t where the x-coordinate equals the input x.
    let low = 0;
    let high = 1;
    let t = 0.5;

    for (let i = 0; i < 20; i += 1) {
      t = (low + high) / 2;
      const x = 3 * (1 - t) ** 2 * t * x1 + 3 * (1 - t) * t ** 2 * x2 + t ** 3;
      if (x < t1) {
        low = t;
      } else {
        high = t;
      }
    }

    return 3 * (1 - t) ** 2 * t * y1 + 3 * (1 - t) * t ** 2 * y2 + t ** 3;
  };

  return sample;
}

const EASINGS = {
  linear: (t) => t,
  ease: cubicBezier(0.25, 0.1, 0.25, 1),
  'ease-in': cubicBezier(0.42, 0, 1, 1),
  'ease-out': cubicBezier(0, 0, 0.58, 1),
  'ease-in-out': cubicBezier(0.42, 0, 0.58, 1),
};

function getEasingFunction(value) {
  const match = /cubic-bezier\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)\s*\)/.exec(
    value,
  );

  if (match) {
    return cubicBezier(parseFloat(match[1]), parseFloat(match[2]), parseFloat(match[3]), parseFloat(match[4]));
  }

  return EASINGS[value.trim()] || EASINGS.linear;
}

function parseTime(value) {
  if (!value) {
    return null;
  }

  const number = parseFloat(value);
  if (!isFinite(number)) {
    return null;
  }

  return value.trim().endsWith('ms') ? number : number * 1000;
}

// Parses the segment of `transition` that animates height.
function parseHeightTransition(transition) {
  if (!transition || transition === 'none') {
    return null;
  }

  for (const segment of transition.split(',')) {
    const parts = segment.trim().split(/\s+/);
    if (!parts.includes('height')) {
      continue;
    }

    const times = [];
    let easingName = 'ease';

    for (const part of parts) {
      if (part === 'height') {
        continue;
      }

      const time = parseTime(part);
      if (time !== null) {
        times.push(time);
      } else if (part) {
        easingName = part;
      }
    }

    return {
      duration: times[0] === undefined ? 0 : times[0],
      delay: times[1] === undefined ? 0 : times[1],
      easing: getEasingFunction(easingName),
    };
  }

  return null;
}

// ------------------ Animation state

function now() {
  return performance.now();
}

function currentState(element) {
  return states.get(element);
}

function valueBefore(element, oldStyleText, oldTarget) {
  const match = oldStyleText ? /(?:^|;)\s*height\s*:\s*([^;]+)/.exec(oldStyleText) : null;

  if (match) {
    const own = parsePx(match[1].trim());

    if (typeof own === "number") {
      return own;
    }
  }

  return oldTarget;
}

function renderedHeight(element) {
  const state = currentState(element);
  const target = computeStaticHeight(element);

  if (!state || state.duration <= 0) {
    return target;
  }

  const elapsed = now() - state.start;

  if (elapsed < state.delay) {
    return state.from;
  }

  if (elapsed >= state.delay + state.duration) {
    return target;
  }

  const progress = state.easing((elapsed - state.delay) / state.duration);

  return state.from + (target - state.from) * progress;
}

function recordTransition(element, oldStyleText) {
  const target = computeStaticHeight(element);
  const parsed = parseHeightTransition(element.style.transition);

  // Sample what was visible at the moment of the change. The old target is
  // derived from the previous inline style (MutationObserver reports the new
  // value), and the previous transition, if any, is sampled against it.
  const previousState = currentState(element);
  const oldTarget = valueBefore(element, oldStyleText, target);
  let previous = oldTarget;

  if (previousState && previousState.duration > 0) {
    const elapsed = now() - previousState.start;

    if (elapsed < previousState.delay) {
      previous = previousState.from;
    } else if (elapsed < previousState.delay + previousState.duration) {
      const progress = previousState.easing((elapsed - previousState.delay) / previousState.duration);
      previous = previousState.from + (oldTarget - previousState.from) * progress;
    } else {
      previous = oldTarget;
    }
  }

  if (!parsed || parsed.duration <= 0) {
    // No height transition: the element follows its static target directly.
    states.delete(element);
    return;
  }

  states.set(element, {
    from: previous,
    start: now(),
    duration: parsed.duration,
    delay: parsed.delay,
    easing: parsed.easing,
  });
}

function headingHeight(element) {
  return renderedHeight(element);
}

function installLayout(window) {
  const NativeMutationObserver = window.MutationObserver;
  const observers = [];

  window.Object.defineProperty(window.HTMLElement.prototype, 'offsetHeight', {
    configurable: true,
    get() {
      return headingHeight(this);
    },
  });

  window.Object.defineProperty(window.HTMLElement.prototype, 'clientHeight', {
    configurable: true,
    get() {
      return headingHeight(this);
    },
  });

  window.HTMLElement.prototype.getBoundingClientRect = function () {
    const height = headingHeight(this);
    return {
      x: 0,
      y: 0,
      width: 100,
      height,
      top: 0,
      right: 100,
      bottom: height,
      left: 0,
      toJSON() {
        return { x: 0, y: 0, width: 100, height, top: 0, right: 100, bottom: height, left: 0 };
      },
    };
  };

  // A browser recalculates style once per task, so several mutations on the
  // same element within one batch collapse into a single style change: the
  // start value is the style before the first mutation and the end value is
  // the final style. Recording each mutation separately would animate
  // intermediate targets the browser never paints.
  const grouped = new NativeMutationObserver((mutations) => {
    const targets = new Map();

    for (const mutation of mutations) {
      if (mutation.type === 'attributes' && mutation.attributeName === 'style') {
        const target = mutation.target;

        if (!targets.has(target)) {
          // `oldValue` is the full style attribute before the first change
          // in this batch.
          targets.set(target, mutation.oldValue);
        }
      }
    }

    for (const [target, oldValue] of targets) {
      recordTransition(target, oldValue);
    }
  });

  grouped.observe(window.document.documentElement, {
    attributes: true,
    attributeFilter: ['style'],
    attributeOldValue: true,
    subtree: true,
  });
  observers.push(grouped);

  window.__layoutStub = { observers };
}

function createDom(html = '<!doctype html><html><body></body></html>', options = {}) {
  const dom = new JSDOM(html, { pretendToBeVisual: true, ...options });
  installLayout(dom.window);
  return dom;
}

module.exports = { createDom, installLayout, computeStaticHeight };
