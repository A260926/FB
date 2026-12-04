/*! pulltorefreshjs - nested refresh build from src/lib (generated for examples/nested-refresh.html) */
var PullToRefresh = (() => {
  var __defProp = Object.defineProperty;
  var __getOwnPropDesc = Object.getOwnPropertyDescriptor;
  var __getOwnPropNames = Object.getOwnPropertyNames;
  var __hasOwnProp = Object.prototype.hasOwnProperty;
  var __export = (target, all) => {
    for (var name in all)
      __defProp(target, name, { get: all[name], enumerable: true });
  };
  var __copyProps = (to, from, except, desc) => {
    if (from && typeof from === "object" || typeof from === "function") {
      for (let key of __getOwnPropNames(from))
        if (!__hasOwnProp.call(to, key) && key !== except)
          __defProp(to, key, { get: () => from[key], enumerable: !(desc = __getOwnPropDesc(from, key)) || desc.enumerable });
    }
    return to;
  };
  var __toCommonJS = (mod) => __copyProps(__defProp({}, "__esModule", { value: true }), mod);

  // src/lib/index.js
  var index_exports = {};
  __export(index_exports, {
    default: () => index_default
  });

  // src/lib/shared.js
  var _shared = {
    // every registered refresh area; gestures never assume a single active one
    handlers: [],
    styleEl: null,
    events: null,
    passive: false,
    pointerEventsEnabled: false,
    supportsPassive: false,
    supportsPointerEvents: typeof window !== "undefined" && !!window.PointerEvent
  };
  try {
    window.addEventListener("test", null, {
      get passive() {
        _shared.supportsPassive = true;
      }
    });
  } catch (e) {
  }
  var shared_default = _shared;

  // src/lib/api.js
  function setupDOM(handler) {
    if (!handler.ptrElement) {
      const ptr = document.createElement("div");
      if (handler.mainElement !== document.body) {
        handler.mainElement.parentNode.insertBefore(ptr, handler.mainElement);
      } else {
        document.body.insertBefore(ptr, document.body.firstChild);
      }
      ptr.classList.add(`${handler.classPrefix}ptr`);
      ptr.innerHTML = handler.getMarkup().replace(/__PREFIX__/g, handler.classPrefix);
      handler.ptrElement = ptr;
      if (typeof handler.onInit === "function") {
        handler.onInit(handler);
      }
      if (!shared_default.styleEl) {
        shared_default.styleEl = document.createElement("style");
        shared_default.styleEl.setAttribute("id", "pull-to-refresh-js-style");
        document.head.appendChild(shared_default.styleEl);
      }
      shared_default.styleEl.textContent = handler.getStyles().replace(/__PREFIX__/g, handler.classPrefix).replace(/\s+/g, " ");
    }
    return handler;
  }
  function onReset(handler) {
    if (!handler.ptrElement || handler.state === "refreshing") return;
    handler.ptrElement.classList.remove(`${handler.classPrefix}refresh`);
    handler.ptrElement.style[handler.cssProp] = "0px";
    clearTimeout(handler.resetTimeout);
    handler.resetTimeout = setTimeout(() => {
      if (!handler.ptrElement || handler.state !== "pending") return;
      if (handler.ptrElement.parentNode) {
        handler.ptrElement.parentNode.removeChild(handler.ptrElement);
      }
      handler.ptrElement = null;
    }, handler.refreshTimeout);
  }
  function update(handler) {
    const iconEl = handler.ptrElement.querySelector(`.${handler.classPrefix}icon`);
    const textEl = handler.ptrElement.querySelector(`.${handler.classPrefix}text`);
    if (iconEl) {
      if (handler.state === "refreshing") {
        iconEl.innerHTML = handler.iconRefreshing;
      } else {
        iconEl.innerHTML = handler.iconArrow;
      }
    }
    if (textEl) {
      if (handler.state === "releasing") {
        textEl.innerHTML = handler.instructionsReleaseToRefresh;
      }
      if (handler.state === "pulling" || handler.state === "pending") {
        textEl.innerHTML = handler.instructionsPullToRefresh;
      }
      if (handler.state === "refreshing") {
        textEl.innerHTML = handler.instructionsRefreshing;
      }
    }
  }
  var api_default = {
    setupDOM,
    onReset,
    update
  };

  // src/lib/events.js
  var SCROLLABLE_OVERFLOW = ["auto", "scroll", "overlay"];
  function screenY(event) {
    if (shared_default.pointerEventsEnabled && shared_default.supportsPointerEvents) {
      return event.screenY;
    }
    return event.touches[0].screenY;
  }
  function isVerticalScrollable(el) {
    if (!el || el.nodeType !== 1) return false;
    const { overflowY } = window.getComputedStyle(el);
    return SCROLLABLE_OVERFLOW.indexOf(overflowY) !== -1;
  }
  function resolveHandler(target) {
    let node = target;
    while (node && node.nodeType === 1) {
      for (let i = shared_default.handlers.length - 1; i >= 0; i -= 1) {
        if (shared_default.handlers[i].triggerElement === node) {
          return shared_default.handlers[i];
        }
      }
      node = node.parentNode;
    }
    return null;
  }
  function hasScrollingAncestor(target, triggerElement) {
    let node = target;
    while (node && node !== triggerElement) {
      if (isVerticalScrollable(node) && node.scrollTop > 0) {
        return true;
      }
      node = node.parentNode;
    }
    return false;
  }
  function createGesture(event, handler) {
    const gesture = {
      id: event.pointerId !== void 0 ? event.pointerId : event.touches[0].identifier,
      handler,
      enabled: false,
      cancelled: false
    };
    if (!handler.shouldPullToRefresh() || hasScrollingAncestor(event.target, handler.triggerElement)) {
      gesture.cancelled = true;
      return gesture;
    }
    gesture.enabled = true;
    return gesture;
  }
  var events_default = () => {
    const _gestures = /* @__PURE__ */ Object.create(null);
    function identifierOf(event) {
      if (event.pointerId !== void 0) {
        return event.pointerId;
      }
      if (event.changedTouches && event.changedTouches.length) {
        return event.changedTouches[0].identifier;
      }
      return event.touches[0].identifier;
    }
    function gestureFor(event) {
      return _gestures[identifierOf(event)];
    }
    function collapsePull(gesture) {
      const target = gesture.handler;
      gesture.cancelled = true;
      delete _gestures[gesture.id];
      if (!target) return;
      if (target.gesture === gesture) {
        target.gesture = null;
      }
      if (target.ptrElement && target.state !== "refreshing") {
        target.ptrElement.classList.remove(`${target.classPrefix}pull`);
        target.ptrElement.classList.remove(`${target.classPrefix}release`);
        target.ptrElement.style[target.cssProp] = "0px";
        target.state = "pending";
        target.pullStartY = target.pullMoveY = null;
        target.dist = target.distResisted = 0;
        clearTimeout(target.resetTimeout);
        target.resetTimeout = setTimeout(() => {
          if (target.ptrElement && target.state === "pending") {
            api_default.onReset(target);
          }
        }, 500);
      }
    }
    function _onStart(e) {
      const identifier = identifierOf(e);
      if (_gestures[identifier] !== void 0) return;
      const liveGestures = Object.keys(_gestures).map((key) => _gestures[key]).filter((gesture2) => gesture2.enabled);
      if (liveGestures.length) {
        liveGestures.forEach((gesture2) => {
          if (gesture2.handler.state === "refreshing") {
            if (gesture2.handler.gesture === gesture2) {
              gesture2.handler.gesture = null;
            }
            gesture2.cancelled = true;
            delete _gestures[gesture2.id];
          } else {
            collapsePull(gesture2);
          }
        });
        _gestures[identifier] = { id: identifier, handler: null, enabled: false, cancelled: true };
        return;
      }
      const handler = resolveHandler(e.target);
      if (!handler) {
        _gestures[identifier] = { id: identifier, handler: null, enabled: false, cancelled: true };
        return;
      }
      const gesture = createGesture(e, handler);
      _gestures[identifier] = gesture;
      handler.gesture = gesture;
      api_default.setupDOM(handler);
      clearTimeout(handler.resetTimeout);
      api_default.update(handler);
      if (gesture.cancelled) {
        handler.resetTimeout = setTimeout(() => {
          if (handler.ptrElement && handler.state === "pending") {
            api_default.onReset(handler);
          }
        }, 500);
        return;
      }
      handler.pullStartY = screenY(e);
    }
    function _onMove(e) {
      const gesture = gestureFor(e);
      if (!gesture || gesture.cancelled) {
        return;
      }
      const target = gesture.handler;
      if (!target || !target.ptrElement) {
        return;
      }
      target.pullMoveY = screenY(e);
      if (target.state === "refreshing") {
        if (e.cancelable && target.shouldPullToRefresh() && target.pullStartY < target.pullMoveY) {
          e.preventDefault();
        }
        return;
      }
      if (target.state === "pending") {
        target.ptrElement.classList.add(`${target.classPrefix}pull`);
        target.state = "pulling";
        api_default.update(target);
      }
      target.dist = target.pullMoveY - target.pullStartY;
      target.distExtra = target.dist - target.distIgnore;
      if (target.distExtra > 0) {
        if (e.cancelable) {
          e.preventDefault();
        }
        target.ptrElement.style[target.cssProp] = `${target.distResisted}px`;
        target.distResisted = target.resistanceFunction(target.distExtra / target.distThreshold) * Math.min(target.distMax, target.distExtra);
        if (target.state === "pulling" && target.distResisted > target.distThreshold) {
          target.ptrElement.classList.add(`${target.classPrefix}release`);
          target.state = "releasing";
          api_default.update(target);
        }
        if (target.state === "releasing" && target.distResisted < target.distThreshold) {
          target.ptrElement.classList.remove(`${target.classPrefix}release`);
          target.state = "pulling";
          api_default.update(target);
        }
      }
    }
    function finishRefresh(handler) {
      if (handler.finished) return;
      handler.finished = true;
      handler.state = "pending";
      api_default.onReset(handler);
    }
    function _onEnd(e) {
      const gesture = gestureFor(e);
      if (!gesture || gesture.cancelled) {
        if (gesture) delete _gestures[gesture.id];
        return;
      }
      const target = gesture.handler;
      delete _gestures[gesture.id];
      target.gesture = null;
      if (!target.ptrElement) {
        return;
      }
      clearTimeout(target.resetTimeout);
      target.resetTimeout = setTimeout(() => {
        if (target.ptrElement && target.state === "pending") {
          api_default.onReset(target);
        }
      }, 500);
      if (target.state === "releasing" && target.distResisted > target.distThreshold) {
        target.state = "refreshing";
        target.ptrElement.style[target.cssProp] = `${target.distReload}px`;
        target.ptrElement.classList.add(`${target.classPrefix}refresh`);
        const lifecycle = target.lifecycle;
        target.finished = false;
        target.refreshTimeoutId = setTimeout(() => {
          if (target.lifecycle !== lifecycle) return;
          let retval;
          try {
            retval = target.onRefresh(() => {
              if (target.lifecycle === lifecycle) finishRefresh(target);
            });
          } catch (err) {
            if (target.lifecycle === lifecycle) finishRefresh(target);
            return;
          }
          if (retval && typeof retval.then === "function") {
            retval.then(
              () => {
                if (target.lifecycle === lifecycle) finishRefresh(target);
              },
              () => {
                if (target.lifecycle === lifecycle) finishRefresh(target);
              }
            );
          }
          if (!retval && !target.onRefresh.length) {
            if (target.lifecycle === lifecycle) finishRefresh(target);
          }
        }, target.refreshTimeout);
      } else {
        if (target.state === "refreshing") {
          return;
        }
        target.ptrElement.style[target.cssProp] = "0px";
        target.state = "pending";
      }
      api_default.update(target);
      target.ptrElement.classList.remove(`${target.classPrefix}release`);
      target.ptrElement.classList.remove(`${target.classPrefix}pull`);
      target.pullStartY = target.pullMoveY = null;
      target.dist = target.distResisted = 0;
    }
    function _onCancel(e) {
      const gesture = gestureFor(e);
      if (!gesture) return;
      collapsePull(gesture);
    }
    function _onScroll() {
      shared_default.handlers.forEach((handler) => {
        if (handler.ptrElement) {
          handler.mainElement.classList.toggle(
            `${handler.classPrefix}top`,
            handler.shouldPullToRefresh()
          );
        }
      });
    }
    const _passiveSettings = shared_default.supportsPassive ? { passive: shared_default.passive || false } : void 0;
    if (shared_default.pointerEventsEnabled && shared_default.supportsPointerEvents) {
      window.addEventListener("pointerup", _onEnd);
      window.addEventListener("pointerdown", _onStart);
      window.addEventListener("pointermove", _onMove, _passiveSettings);
      window.addEventListener("pointercancel", _onCancel);
    } else {
      window.addEventListener("touchend", _onEnd);
      window.addEventListener("touchstart", _onStart);
      window.addEventListener("touchmove", _onMove, _passiveSettings);
      window.addEventListener("touchcancel", _onCancel);
    }
    window.addEventListener("scroll", _onScroll);
    return {
      onTouchEnd: _onEnd,
      onTouchStart: _onStart,
      onTouchMove: _onMove,
      onTouchCancel: _onCancel,
      onScroll: _onScroll,
      destroy() {
        if (shared_default.pointerEventsEnabled && shared_default.supportsPointerEvents) {
          window.removeEventListener("pointerdown", _onStart);
          window.removeEventListener("pointerup", _onEnd);
          window.removeEventListener("pointermove", _onMove, _passiveSettings);
          window.removeEventListener("pointercancel", _onCancel);
        } else {
          window.removeEventListener("touchstart", _onStart);
          window.removeEventListener("touchend", _onEnd);
          window.removeEventListener("touchmove", _onMove, _passiveSettings);
          window.removeEventListener("touchcancel", _onCancel);
        }
        window.removeEventListener("scroll", _onScroll);
      }
    };
  };

  // src/lib/markup.js
  var markup_default = `
<div class="__PREFIX__box">
  <div class="__PREFIX__content">
    <div class="__PREFIX__icon"></div>
    <div class="__PREFIX__text"></div>
  </div>
</div>
`;

  // src/lib/styles.js
  var styles_default = `
.__PREFIX__ptr {
  box-shadow: inset 0 -3px 5px rgba(0, 0, 0, 0.12);
  pointer-events: none;
  font-size: 0.85em;
  font-weight: bold;
  top: 0;
  height: 0;
  transition: height 0.3s, min-height 0.3s;
  text-align: center;
  width: 100%;
  overflow: hidden;
  display: flex;
  align-items: flex-end;
  align-content: stretch;
}

.__PREFIX__box {
  padding: 10px;
  flex-basis: 100%;
}

.__PREFIX__pull {
  transition: none;
}

.__PREFIX__text {
  margin-top: .33em;
  color: rgba(0, 0, 0, 0.3);
}

.__PREFIX__icon {
  color: rgba(0, 0, 0, 0.3);
  transition: transform .3s;
}

/*
When at the top of the page, disable vertical overscroll so passive touch
listeners can take over.
*/
.__PREFIX__top {
  touch-action: pan-x pan-down pinch-zoom;
}

.__PREFIX__release .__PREFIX__icon {
  transform: rotate(180deg);
}
`;

  // src/lib/defaults.js
  var defaults_default = {
    distThreshold: 60,
    distMax: 80,
    distReload: 50,
    distIgnore: 0,
    mainElement: "body",
    triggerElement: "body",
    ptrElement: ".ptr",
    classPrefix: "ptr--",
    cssProp: "min-height",
    iconArrow: "&#8675;",
    iconRefreshing: "&hellip;",
    instructionsPullToRefresh: "Pull down to refresh",
    instructionsReleaseToRefresh: "Release to refresh",
    instructionsRefreshing: "Refreshing",
    refreshTimeout: 500,
    getMarkup: () => markup_default,
    getStyles: () => styles_default,
    onInit: () => {
    },
    onRefresh: () => location.reload(),
    resistanceFunction: (t) => Math.min(1, t / 2.5),
    shouldPullToRefresh: () => !window.scrollY
  };

  // src/lib/setup.js
  var _methods = ["mainElement", "ptrElement", "triggerElement"];
  var setup_default = (options) => {
    const _handler = {};
    Object.keys(defaults_default).forEach((key) => {
      _handler[key] = options[key] || defaults_default[key];
    });
    _handler.refreshTimeout = typeof options.refreshTimeout === "number" ? options.refreshTimeout : defaults_default.refreshTimeout;
    _methods.forEach((method) => {
      if (typeof _handler[method] === "string") {
        _handler[method] = document.querySelector(_handler[method]);
      }
    });
    _handler.state = "pending";
    _handler.pullStartY = null;
    _handler.pullMoveY = null;
    _handler.dist = 0;
    _handler.distResisted = 0;
    _handler.distExtra = 0;
    _handler.resetTimeout = null;
    _handler.refreshTimeoutId = null;
    _handler.lifecycle = 0;
    _handler.finished = false;
    _handler.gesture = null;
    if (!shared_default.events) {
      shared_default.events = events_default();
    }
    _handler.contains = (target) => {
      return _handler.triggerElement.contains(target);
    };
    _handler.destroy = () => {
      if (_handler.gesture) {
        _handler.gesture.cancelled = true;
        _handler.gesture = null;
      }
      clearTimeout(_handler.resetTimeout);
      clearTimeout(_handler.refreshTimeoutId);
      _handler.lifecycle += 1;
      _handler.finished = true;
      if (_handler.ptrElement && _handler.ptrElement.parentNode) {
        _handler.ptrElement.parentNode.removeChild(_handler.ptrElement);
      }
      _handler.ptrElement = null;
      _handler.state = "pending";
      const offset = shared_default.handlers.indexOf(_handler);
      if (offset !== -1) {
        shared_default.handlers.splice(offset, 1);
      }
    };
    return _handler;
  };

  // src/lib/index.js
  var index_default = {
    setPassiveMode(isPassive) {
      shared_default.passive = isPassive;
    },
    setPointerEventsMode(isEnabled) {
      shared_default.pointerEventsEnabled = isEnabled;
    },
    destroyAll() {
      if (shared_default.events) {
        shared_default.events.destroy();
        shared_default.events = null;
      }
      shared_default.handlers.slice().forEach((h) => {
        h.destroy();
      });
    },
    init(options = {}) {
      const handler = setup_default(options);
      shared_default.handlers.push(handler);
      return handler;
    },
    // export utils for testing
    _: {
      setupHandler: setup_default,
      setupEvents: events_default,
      setupDOM: api_default.setupDOM,
      onReset: api_default.onReset,
      update: api_default.update
    }
  };
  return __toCommonJS(index_exports);
})();
PullToRefresh = PullToRefresh.default || PullToRefresh;
