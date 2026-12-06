
var mixin      = require('./util/mixin'),
    Exception  = require('./util/exception'),
    plugin     = require('./plugin'),
    UNOBSERVED = [ null, [] ];

//-------------------------------------------------------------------------------------------------

var CANCELLED = 'cancelled',  // returned when a pending transition is cancelled before its state commits
    TOO_LATE  = 'too-late',   // returned when cancel() arrives after the state has already committed
    NOOP      = function() {};

//-------------------------------------------------------------------------------------------------

function JSM(context, config) {
  this.context        = context;
  this.config         = config;
  this.state          = config.init.from;
  this.observers      = [context];
  this.pending        = false;
  this.currentTransit = null;
}

//-------------------------------------------------------------------------------------------------

mixin(JSM.prototype, {

  init: function(args) {
    mixin(this.context, this.config.data.apply(this.context, args));
    plugin.hook(this, 'init');
    if (this.config.init.active)
      return this.fire(this.config.init.name, []);
  },

  is: function(state) {
    return Array.isArray(state) ? (state.indexOf(this.state) >= 0) : (this.state === state);
  },

  isPending: function() {
    return this.pending;
  },

  can: function(transition) {
    return !this.isPending() && !!this.seek(transition);
  },

  cannot: function(transition) {
    return !this.can(transition);
  },

  allStates: function() {
    return this.config.allStates();
  },

  allTransitions: function() {
    return this.config.allTransitions();
  },

  transitions: function() {
    return this.config.transitionsFor(this.state);
  },

  seek: function(transition, args) {
    var wildcard = this.config.defaults.wildcard,
        entry    = this.config.transitionFor(this.state, transition),
        to       = entry && entry.to;
    if (typeof to === 'function')
      return to.apply(this.context, args);
    else if (to === wildcard)
      return this.state
    else
      return to
  },

  fire: function(transition, args) {
    return this.transit(transition, this.state, this.seek(transition, args), args);
  },

  transit: function(transition, from, to, args) {

    var lifecycle = this.config.lifecycle,
        changed   = this.config.options.observeUnchangedState || (from !== to);

    if (!to)
      return this.context.onInvalidTransition(transition, from, to);

    if (this.isPending())
      return this.context.onPendingTransition(transition, from, to);

    this.config.addState(to);  // might need to add this state if it's unknown (e.g. conditional transition or goto)

    var record = this.beginTransit();

    args.unshift({             // this context will be passed to each lifecycle event observer
      transition: transition,
      from:       from,
      to:         to,
      fsm:        this.context
    });

    return this.observeEvents([
                this.observersForEvent(lifecycle.onBefore.transition),
                this.observersForEvent(lifecycle.onBefore[transition]),
      changed ? this.observersForEvent(lifecycle.onLeave.state) : UNOBSERVED,
      changed ? this.observersForEvent(lifecycle.onLeave[from]) : UNOBSERVED,
                this.observersForEvent(lifecycle.on.transition),
      changed ? [ 'doTransit', [ this ] ]                       : UNOBSERVED,
      changed ? this.observersForEvent(lifecycle.onEnter.state) : UNOBSERVED,
      changed ? this.observersForEvent(lifecycle.onEnter[to])   : UNOBSERVED,
      changed ? this.observersForEvent(lifecycle.on[to])        : UNOBSERVED,
                this.observersForEvent(lifecycle.onAfter.transition),
                this.observersForEvent(lifecycle.onAfter[transition]),
                this.observersForEvent(lifecycle.on[transition])
    ], args, record);
  },

  cancel: function() {
    var record = this.currentTransit;
    if (!this.isPending() || !record)
      return false;                        // no transition in progress, nothing to cancel
    if (record.committed)
      return TOO_LATE;                     // state already committed, transition must run to completion
    record.cancelled = true;               // prevents any further lifecycle events for this transition
    return this.endTransit(record, CANCELLED);
  },

  beginTransit: function() {
    this.pending = true;
    this.currentTransit = {
      committed: false,   // set once doTransit assigns the new state
      cancelled: false,   // set when cancel() interrupts this transition before commit
      promise:   null,    // lazily created the first time a lifecycle observer returns a promise
      resolve:   null,
      reject:    null
    };
    return this.currentTransit;
  },

  endTransit: function(record, result) {
    if (this.currentTransit === record) {
      this.pending        = false;
      this.currentTransit = null;
    }
    if (record.resolve)
      record.resolve(result); // a promise settles at most once, so a cancelled transition stays cancelled
    return result;
  },

  failTransit: function(record, error) {
    if (this.currentTransit === record) {
      this.pending        = false;
      this.currentTransit = null;
    }
    if (record.reject)
      record.reject(error);
    else
      throw error;
  },

  doTransit: function(lifecycle) {
    if (this.currentTransit)
      this.currentTransit.committed = true;
    this.state = lifecycle.to;
  },

  observe: function(args) {
    if (args.length === 2) {
      var observer = {};
      observer[args[0]] = args[1];
      this.observers.push(observer);
    }
    else {
      this.observers.push(args[0]);
    }
  },

  observersForEvent: function(event) { // TODO: this could be cached
    var n = 0, max = this.observers.length, observer, result = [];
    for( ; n < max ; n++) {
      observer = this.observers[n];
      if (observer[event])
        result.push(observer);
    }
    return [ event, result, true ]
  },

  observeEvents: function(events, args, record, previousEvent, previousResult) {
    if (events.length === 0) {
      return this.endTransit(record, previousResult === undefined ? true : previousResult);
    }

    var event     = events[0][0],
        observers = events[0][1],
        pluggable = events[0][2];

    args[0].event = event;
    if (event && pluggable && event !== previousEvent)
      plugin.hook(this, 'lifecycle', args);

    if (record.cancelled)
      return CANCELLED; // a plugin lifecycle hook cancelled the transition

    if (observers.length === 0) {
      events.shift();
      return this.observeEvents(events, args, record, event, previousResult);
    }
    else {
      var observer = observers.shift(),
          result = observer[event].apply(observer, args);
      if (record.cancelled) {
        if (result && typeof result.then === 'function')
          result.then(NOOP, NOOP); // the abandoned promise must never surface an unhandled rejection
        return CANCELLED;
      }
      else if (result && typeof result.then === 'function') {
        return this.waitForObserver(record, result, events, args, event);
      }
      else if (result === false) {
        return this.endTransit(record, false);
      }
      else {
        return this.observeEvents(events, args, record, event, result);
      }
    }
  },

  waitForObserver: function(record, thenable, events, args, event) {
    var self = this;
    if (!record.promise) {
      record.promise = new Promise(function(resolve, reject) {
        record.resolve = resolve;
        record.reject  = reject;
      });
    }
    thenable.then(
      function(value) { self.resumeTransit(record, events, args, event, value); },
      function(error) { self.rejectTransit(record, error);                      }
    );
    return record.promise;
  },

  resumeTransit: function(record, events, args, event, value) {
    if (record !== this.currentTransit)
      return; // a cancelled (or superseded) transition must not disturb the current one
    try {
      this.observeEvents(events, args, record, event, value);
    }
    catch (error) {
      this.failTransit(record, error);
    }
  },

  rejectTransit: function(record, error) {
    if (record !== this.currentTransit)
      return; // swallow a late rejection from a cancelled transition
    this.failTransit(record, error);
  },

  onInvalidTransition: function(transition, from, to) {
    throw new Exception("transition is invalid in current state", transition, from, to, this.state);
  },

  onPendingTransition: function(transition, from, to) {
    throw new Exception("transition is invalid while previous transition is still in progress", transition, from, to, this.state);
  }

});

//-------------------------------------------------------------------------------------------------

module.exports = JSM;

//-------------------------------------------------------------------------------------------------
