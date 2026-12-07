'use strict';

var shimmer = require('../shimmer/index.cjs');
var wrap    = shimmer.wrap;
var unwrap  = shimmer.unwrap;

// Default to complaining loudly when things don't go according to plan.
// dunderscores are boring
var SYMBOL = 'wrap@before';

// ---------------------------------------------------------------------------
// Registration aware hooks.
//
// The legacy wrapEmitter below associates a single piece of state with a
// *function object* (via emitter[SYMBOL]).  That is not enough to describe
// several registrations of the same function: the same function can be added
// to two emitters, or twice to the same event, and every one of those slots
// needs its own metadata.  registerHooks therefore keeps the metadata on a
// private per-registration dispatcher which is stored in the emitter's
// listener slot.  The dispatcher is transparent to the public EventEmitter
// surface: listeners()/rawListeners()/newListener/removeListener keep seeing
// the original callbacks.
// ---------------------------------------------------------------------------

var SLOT   = Symbol('wrap@registration');
var HOOKS  = Symbol('wrap@hooks');

// Sets a property on an object, preserving its enumerability.
function defineProperty(obj, name, value) {
  var enumerable = !!obj[name] && obj.propertyIsEnumerable(name);
  Object.defineProperty(obj, name, {
    configurable: true,
    enumerable: enumerable,
    writable: true,
    value: value
  });
}

function defineHidden(obj, name, value) {
  Object.defineProperty(obj, name, {
    configurable: true,
    enumerable: false,
    writable: true,
    value: value
  });
}

function checkListener(listener) {
  if (typeof listener !== 'function') {
    throw new TypeError('The "listener" argument must be of type function');
  }
}

function checkEmitter(emitter) {
  if (!emitter || !emitter.on || !emitter.addListener ||
      !emitter.removeListener || !emitter.emit) {
    throw new Error('can only wrap real EEs');
  }
}

/**
 * Create the wrapper function stored in a listener slot.  Every call runs the
 * hook chain that was captured when the slot was registered.  Arguments and
 * receiver are passed through untouched.
 */
function makeDispatcher(slot) {
  function dispatcher() {
    var args = Array.prototype.slice.call(arguments);
    return invokeSlot(slot, this, args);
  }

  defineHidden(dispatcher, SLOT, slot);
  // Native EventEmitter treats `.listener` as the public identity of a
  // listener wrapper.  listeners(), newListener and removeListener all
  // understand this property, so exposing the original callback here keeps
  // the wrapper invisible to observers.
  dispatcher.listener = slot.original;
  slot.dispatcher = dispatcher;
  return dispatcher;
}

/**
 * A native style once() wrapper.  It removes itself *before* invoking the
 * listener, ignores later calls, and hands the listener the emitter as
 * receiver (exactly like Node's internal _onceWrap).
 */
function makeOnceDispatcher(emitter, type, slot) {
  function wrapper() {
    if (slot.fired) return undefined;
    slot.fired = true;
    emitter.removeListener(type, wrapper);

    var args = Array.prototype.slice.call(arguments);
    // Native EventEmitter always invokes handlers with the emitter as `this`;
    // honour it rather than hardcoding the binding-time emitter.
    return invokeSlot(slot, this, args);
  }

  defineHidden(wrapper, SLOT, slot);
  wrapper.listener = slot.original;
  slot.dispatcher = wrapper;
  return wrapper;
}

function captureEntries(state, original, eventName) {
  var entries = [];
  for (var i = 0; i < state.hooks.length; i++) {
    var hook = state.hooks[i];
    var meta;
    if (typeof hook.capture === 'function') {
      meta = hook.capture(original, eventName);
    }
    entries.push({ hook: hook, meta: meta });
  }
  return entries;
}

function makeSlot(state, original, eventName, once, emitter) {
  return {
    original: original,
    eventName: eventName,
    once: !!once,
    fired: false,
    emitter: emitter,
    entries: captureEntries(state, original, eventName)
  };
}

function invokeSlot(slot, receiver, args) {
  var call = function invokeOriginal() {
    return Reflect.apply(slot.original, receiver, args);
  };

  // Compose hooks in attachment order: the first hook is outermost.
  for (var i = slot.entries.length - 1; i >= 0; i--) {
    call = (function (entry, inner) {
      return function invokeHook() {
        if (typeof entry.hook.invoke !== 'function') return inner();
        return entry.hook.invoke(entry.meta, inner, receiver, args);
      };
    })(slot.entries[i], call);
  }

  return call();
}

function createState(emitter) {
  var state = {
    hooks: [],
    keys: new Map(),
    originals: {}
  };

  defineHidden(emitter, HOOKS, state);

  var baseAdd      = emitter.on;
  var basePrepend  = emitter.prependListener;
  var baseEmit     = emitter.emit;
  var baseRaw      = emitter.rawListeners;

  state.originals.add = baseAdd;
  state.originals.prepend = basePrepend;
  state.originals.emit = baseEmit;
  state.originals.rawListeners = baseRaw;

  function addListener(type, listener) {
    return addRegistration(emitter, state, type, listener, false, baseAdd);
  }

  function prependListener(type, listener) {
    return addRegistration(emitter, state, type, listener, true, basePrepend);
  }

  function once(type, listener) {
    checkListener(listener);
    var slot = makeSlot(state, listener, type, true, emitter);
    var wrapper = makeOnceDispatcher(emitter, type, slot);
    return Reflect.apply(baseAdd, emitter, [type, wrapper]);
  }

  function prependOnceListener(type, listener) {
    checkListener(listener);
    var slot = makeSlot(state, listener, type, true, emitter);
    var wrapper = makeOnceDispatcher(emitter, type, slot);
    return Reflect.apply(basePrepend, emitter, [type, wrapper]);
  }

  function rawListeners(type) {
    var raw = Reflect.apply(baseRaw, emitter, [type]);
    return raw.map(function (fn) {
      var slot = fn && fn[SLOT];
      // Plain registrations expose the original callback; once registrations
      // expose the native style wrapper with its .listener property.
      return slot && !slot.once ? slot.original : fn;
    });
  }

  function emit(type) {
    var args = Array.prototype.slice.call(arguments);
    // removeListener observer callbacks receive (eventType, listener).  The
    // native emitter already unwraps `.listener` for single slots, but the
    // array branch forwards the raw argument; expose the original callback
    // there so meta-events never see the private dispatcher.
    if (type === 'removeListener' && args.length > 2) {
      var listener = args[2];
      var slot = listener && listener[SLOT];
      if (slot) args[2] = slot.original;
    }
    return Reflect.apply(baseEmit, emitter, args);
  }

  defineProperty(emitter, 'on', addListener);
  defineProperty(emitter, 'addListener', addListener);
  defineProperty(emitter, 'prependListener', prependListener);
  defineProperty(emitter, 'once', once);
  defineProperty(emitter, 'prependOnceListener', prependOnceListener);
  defineProperty(emitter, 'rawListeners', rawListeners);
  defineProperty(emitter, 'emit', emit);

  return state;
}

function addRegistration(emitter, state, type, listener, prepend, base) {
  checkListener(listener);

  var slot = makeSlot(state, listener, type, false, emitter);
  var dispatcher = makeDispatcher(slot);
  return Reflect.apply(base, emitter, [type, dispatcher]);
}

function registerHooks(emitter, key, hooks) {
  checkEmitter(emitter);

  if (!key || (typeof key !== 'object' && typeof key !== 'function')) {
    throw new TypeError('registerHooks requires an object key');
  }

  var state = emitter[HOOKS];
  if (!state) state = createState(emitter);

  // Repeated registration of the same emitter/key is idempotent: the first
  // hooks remain, no additional invocation layer is installed.
  if (state.keys.has(key)) return emitter;

  hooks = hooks || {};
  var entry = {
    key: key,
    capture: typeof hooks.capture === 'function' ? hooks.capture : null,
    invoke: typeof hooks.invoke === 'function' ? hooks.invoke : null
  };

  state.keys.set(key, entry);
  state.hooks.push(entry);

  return emitter;
}

// ---------------------------------------------------------------------------
// Legacy helper.  This keeps its original semantics: onAddListener is run for
// each newly observed listener and onEmit may wrap listeners at emit time.
// ---------------------------------------------------------------------------

function _process(self, listeners) {
  var l = listeners.length;
  for (var p = 0; p < l; p++) {
    var listener = listeners[p];
    // set up the listener so that onEmit can do whatever it needs
    var before = self[SYMBOL];
    if (typeof before === 'function') {
      before(listener);
    }
    else if (Array.isArray(before)) {
      var length = before.length;
      for (var i = 0; i < length; i++) before[i](listener);
    }
  }
}

function _listeners(self, event) {
  var listeners;
  listeners = self._events && self._events[event];
  if (!Array.isArray(listeners)) {
    if (listeners) {
      listeners = [listeners];
    }
    else {
      listeners = [];
    }
  }

  return listeners;
}

function _findAndProcess(self, event, before) {
  var after = _listeners(self, event);
  var unprocessed = after.filter(function(fn) { return before.indexOf(fn) === -1; });
  if (unprocessed.length > 0) _process(self, unprocessed);
}

function _wrap(unwrapped, visit) {
  if (!unwrapped) return;

  var wrapped = unwrapped;
  if (typeof unwrapped === 'function') {
    wrapped = visit(unwrapped);
  }
  else if (Array.isArray(unwrapped)) {
    wrapped = [];
    for (var i = 0; i < unwrapped.length; i++) {
      wrapped[i] = visit(unwrapped[i]);
    }
  }
  return wrapped;
}

function wrapEmitter(emitter, onAddListener, onEmit) {
  if (!emitter || !emitter.on || !emitter.addListener ||
      !emitter.removeListener || !emitter.emit) {
    throw new Error("can only wrap real EEs");
  }

  if (!onAddListener) throw new Error("must have function to run on listener addition");
  if (!onEmit) throw new Error("must have function to wrap listeners when emitting");

  /* Attach a context to a listener, and make sure that this hook stays
   * attached to the emitter forevermore.
   */
  function adding(on) {
    return function added(event, listener) {
      var existing = _listeners(this, event).slice();

      try {
        var returned = on.call(this, event, listener);
        _findAndProcess(this, event, existing);
        return returned;
      }
      finally {
        // old-style streaming overwrites .on and .addListener, so rewrap
        if (!this.on.__wrapped) wrap(this, 'on', adding);
        if (!this.addListener.__wrapped) wrap(this, 'addListener', adding);
      }
    };
  }

  function emitting(emit) {
    return function emitted(event) {
      if (!this._events || !this._events[event]) return emit.apply(this, arguments);

      var unwrapped = this._events[event];

      /* Ensure that if removeListener gets called, it's working with the
       * unwrapped listeners.
       */
      function remover(removeListener) {
        return function removed() {
          this._events[event] = unwrapped;
          try {
            return removeListener.apply(this, arguments);
          }
          finally {
            unwrapped = this._events[event];
            this._events[event] = _wrap(unwrapped, onEmit);
          }
        };
      }
      wrap(this, 'removeListener', remover);

      try {
        /* At emit time, ensure that whatever else is going on, removeListener will
         * still work while at the same time running whatever hooks are necessary to
         * make sure the listener is run in the correct context.
         */
        this._events[event] = _wrap(unwrapped, onEmit);
        return emit.apply(this, arguments);
      }
      finally {
        /* Ensure that regardless of what happens when preparing and running the
         * listeners, the status quo ante is restored before continuing.
         */
        unwrap(this, 'removeListener');
        this._events[event] = unwrapped;
      }
    };
  }

  // support multiple onAddListeners
  if (!emitter[SYMBOL]) {
    defineProperty(emitter, SYMBOL, onAddListener);
  }
  else if (typeof emitter[SYMBOL] === 'function') {
    defineProperty(emitter, SYMBOL, [emitter[SYMBOL], onAddListener]);
  }
  else if (Array.isArray(emitter[SYMBOL])) {
    emitter[SYMBOL].push(onAddListener);
  }

  // only wrap the core functions once
  if (!emitter.__wrapped) {
    wrap(emitter, 'addListener', adding);
    wrap(emitter, 'on',          adding);
    wrap(emitter, 'emit',        emitting);

    defineProperty(emitter, '__unwrap', function () {
      unwrap(emitter, 'addListener');
      unwrap(emitter, 'on');
      unwrap(emitter, 'emit');
      delete emitter[SYMBOL];
      delete emitter.__wrapped;
    });
    defineProperty(emitter, '__wrapped', true);
  }
}

wrapEmitter.registerHooks = registerHooks;

module.exports = wrapEmitter;
