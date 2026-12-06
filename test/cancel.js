import test                from 'ava'
import StateMachine        from '../src/app'
import StateMachineHistory from '../src/plugin/history'
import LifecycleLogger     from './helpers/lifecycle_logger'

//-------------------------------------------------------------------------------------------------

function defer() {
  var resolve, reject,
      promise = new Promise(function(res, rej) { resolve = res; reject = rej; });
  return { promise: promise, resolve: resolve, reject: reject };
}

function tick(ms) {
  return new Promise(function(resolve) { setTimeout(resolve, ms || 0); });
}

//-------------------------------------------------------------------------------------------------

test('cancel while waiting in a before hook preserves state and stops the remaining lifecycle', t => {

  var gate   = defer(),
      logger = new LifecycleLogger(),
      fsm    = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onBeforeTransition: logger,
          onBeforeMelt:       function(lifecycle) { logger(lifecycle); return gate.promise; },
          onLeaveState:       logger,
          onLeaveSolid:       logger,
          onTransition:       logger,
          onEnterState:       logger,
          onEnterLiquid:      logger,
          onAfterTransition:  logger,
          onAfterMelt:        logger
        }
      });

  logger.clear(); // ignore the init transition

  var result = fsm.melt();

  t.false(fsm.can('melt'))
  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.state, 'solid')
  t.true(fsm.can('melt')) // a new transition can be fired immediately

  t.deepEqual(logger.log, [
    { event: 'onBeforeTransition', transition: 'melt', from: 'solid', to: 'liquid', current: 'solid' },
    { event: 'onBeforeMelt',       transition: 'melt', from: 'solid', to: 'liquid', current: 'solid' }
  ])

  return result.then(function(value) {
    t.is(value, 'cancelled')
    gate.resolve() // late resolution of the abandoned hook promise
    return tick(10)
  }).then(function() {
    t.is(fsm.state, 'solid')
    t.is(logger.log.length, 2, 'no further lifecycle events fired after the cancel')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel while waiting in a leave hook keeps existing side effects but stops the remaining lifecycle', t => {

  var gate        = defer(),
      sideEffects = [],
      fsm         = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onBeforeMelt:  function() { sideEffects.push('before') },
          onLeaveSolid:  function() { sideEffects.push('leave'); return gate.promise; },
          onTransition:  function() { sideEffects.push('transition') },
          onEnterLiquid: function() { sideEffects.push('enter') },
          onAfterMelt:   function() { sideEffects.push('after') }
        }
      });

  sideEffects.length = 0 // ignore the init transition

  var result = fsm.melt()

  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.state, 'solid')
  t.deepEqual(sideEffects, [ 'before', 'leave' ], 'side effects that already happened are not rolled back')

  return result.then(function(value) {
    t.is(value, 'cancelled')
    gate.resolve()
    return tick(10)
  }).then(function() {
    t.is(fsm.state, 'solid')
    t.deepEqual(sideEffects, [ 'before', 'leave' ], 'no further hooks ran after the cancel')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel while waiting on the transition hook is still before the commit', t => {

  var gate = defer(),
      fsm  = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onTransition: function(lifecycle) { if (lifecycle.transition === 'melt') return gate.promise; }
        }
      });

  var result = fsm.melt()

  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.state, 'solid')

  return result.then(function(value) {
    t.is(value, 'cancelled')
    gate.resolve()
    return tick(10)
  }).then(function() {
    t.is(fsm.state, 'solid')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel while waiting in an enter hook is too late and the transition completes', t => {

  var gate   = defer(),
      logger = new LifecycleLogger(),
      fsm    = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onEnterLiquid: function(lifecycle) { logger(lifecycle); return gate.promise; },
          onAfterMelt:   logger
        }
      });

  var result = fsm.melt()

  t.is(fsm.state, 'liquid', 'state was already committed')
  t.is(fsm.cancel(), 'too-late')
  t.false(fsm.can('melt'), 'transition is still in progress')

  gate.resolve()

  return result.then(function(value) {
    t.is(value, true, 'transition completed normally')
    t.is(fsm.state, 'liquid', 'state was not silently reverted')
    t.deepEqual(logger.log, [
      { event: 'onEnterLiquid', transition: 'melt', from: 'solid', to: 'liquid', current: 'liquid' },
      { event: 'onAfterMelt',   transition: 'melt', from: 'solid', to: 'liquid', current: 'liquid' }
    ], 'remaining hooks still ran')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel while waiting in an after hook is too late', t => {

  var gate = defer(),
      fsm  = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onAfterMelt: function() { return gate.promise; }
        }
      });

  var result = fsm.melt()

  t.is(fsm.state, 'liquid')
  t.is(fsm.cancel(), 'too-late')

  gate.resolve()

  return result.then(function(value) {
    t.is(value, true)
    t.is(fsm.state, 'liquid')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel with no transition in progress returns false', t => {

  var fsm = new StateMachine({
    init: 'solid',
    transitions: [
      { name: 'melt', from: 'solid', to: 'liquid' }
    ]
  });

  t.is(fsm.cancel(), false)

  fsm.melt()

  t.is(fsm.state, 'liquid')
  t.is(fsm.cancel(), false)

})

//-------------------------------------------------------------------------------------------------

test('duplicate cancel settles the transition exactly once', t => {

  var gate = defer(),
      fsm  = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onBeforeMelt: function() { return gate.promise; }
        }
      });

  var settlements = [],
      result      = fsm.melt()

  result.then(function(value) { settlements.push([ 'resolved', value ]) },
              function(error) { settlements.push([ 'rejected', error ]) })

  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.cancel(), false, 'second cancel finds nothing pending')
  t.is(fsm.state, 'solid')

  return tick(10).then(function() {
    t.deepEqual(settlements, [ [ 'resolved', 'cancelled' ] ], 'settled exactly once')
    gate.resolve() // late resolution must not settle it again
    return tick(10)
  }).then(function() {
    t.deepEqual(settlements, [ [ 'resolved', 'cancelled' ] ])
    t.is(fsm.state, 'solid')
  })

})

//-------------------------------------------------------------------------------------------------

test('observer can synchronously cancel a transition', t => {

  var shouldCancel = true,
      logger       = new LifecycleLogger(),
      fsm          = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onBeforeTransition: logger,
          onBeforeMelt:       function(lifecycle) { logger(lifecycle); if (shouldCancel) { shouldCancel = false; this.cancel(); } },
          onLeaveState:       logger,
          onLeaveSolid:       logger,
          onTransition:       logger,
          onEnterState:       logger,
          onEnterLiquid:      logger,
          onAfterTransition:  logger,
          onAfterMelt:        logger
        }
      });

  logger.clear() // ignore the init transition

  t.is(fsm.melt(), 'cancelled')
  t.is(fsm.state, 'solid')
  t.deepEqual(logger.log, [
    { event: 'onBeforeTransition', transition: 'melt', from: 'solid', to: 'liquid', current: 'solid' },
    { event: 'onBeforeMelt',       transition: 'melt', from: 'solid', to: 'liquid', current: 'solid' }
  ])

  t.is(fsm.melt(), true, 'a new transition can be fired immediately')
  t.is(fsm.state, 'liquid')

})

//-------------------------------------------------------------------------------------------------

test('external observer can synchronously cancel via lifecycle.fsm', t => {

  var fsm = new StateMachine({
    init: 'solid',
    transitions: [
      { name: 'melt', from: 'solid', to: 'liquid' }
    ]
  });

  fsm.observe('onBeforeMelt', function(lifecycle) { lifecycle.fsm.cancel(); })

  t.is(fsm.melt(), 'cancelled')
  t.is(fsm.state, 'solid')

})

//-------------------------------------------------------------------------------------------------

test('a rejected hook promise still rejects the transition when it was not cancelled', t => {

  var fsm = new StateMachine({
    init: 'solid',
    transitions: [
      { name: 'melt', from: 'solid', to: 'liquid' }
    ],
    methods: {
      onBeforeMelt: function() {
        return new Promise(function(resolve, reject) {
          setTimeout(function() { reject(new Error('nope')); }, 10);
        });
      }
    }
  });

  return fsm.melt().then(
    function()      { t.fail('should have rejected') },
    function(error) {
      t.is(error.message, 'nope')
      t.is(fsm.state, 'solid')
      t.true(fsm.can('melt'))
    }
  )

})

//-------------------------------------------------------------------------------------------------

test('a second transition cannot fire while waiting, but can immediately after cancel', t => {

  var gate = defer(),
      fsm  = new StateMachine({
        init: 'A',
        transitions: [
          { name: 'step',  from: 'A', to: 'B' },
          { name: 'other', from: '*', to: 'X' }
        ],
        methods: {
          onBeforeStep: function() { return gate.promise; }
        }
      });

  var result = fsm.step()

  t.false(fsm.can('other'))
  var error = t.throws(function() { fsm.other(); })
  t.is(error.message,    'transition is invalid while previous transition is still in progress')
  t.is(error.transition, 'other')
  t.is(error.from,       'A')
  t.is(error.to,         'X')
  t.is(error.current,    'A')

  t.is(fsm.cancel(), 'cancelled')
  t.true(fsm.can('other'))

  t.is(fsm.other(), true, 'new transition fires immediately after the cancel')
  t.is(fsm.state, 'X')

  gate.resolve() // late resolution of the old hook promise must not pollute

  return tick(10).then(function() {
    t.is(fsm.state, 'X')
    return result
  }).then(function(value) {
    t.is(value, 'cancelled')
  })

})

//-------------------------------------------------------------------------------------------------

test('late resolution of a cancelled transition does not pollute a new async transition', t => {

  var gate1 = defer(),
      gate2 = defer(),
      fsm   = new StateMachine({
        init: 'A',
        transitions: [
          { name: 'step',  from: 'A', to: 'B' },
          { name: 'other', from: '*', to: 'X' }
        ],
        methods: {
          onBeforeStep:  function() { return gate1.promise; },
          onBeforeOther: function() { return gate2.promise; }
        }
      });

  var first = fsm.step()

  t.is(fsm.cancel(), 'cancelled')

  var second = fsm.other() // new async transition fires immediately
  t.is(fsm.state, 'A', 'new transition has not committed yet')

  gate2.resolve()

  return second.then(function(value) {
    t.is(value, true)
    t.is(fsm.state, 'X')
    gate1.resolve() // old hook promise resolves late
    return tick(10)
  }).then(function() {
    t.is(fsm.state, 'X', 'old promise did not pollute the new transition')
    return first
  }).then(function(value) {
    t.is(value, 'cancelled', 'old transition settled exactly once, as cancelled')
  })

})

//-------------------------------------------------------------------------------------------------

test.serial('late rejection of a cancelled transition is swallowed without an unhandled rejection', t => {

  var unhandled   = [],
      onUnhandled = function(reason) { unhandled.push(reason); },
      gate        = defer(),
      fsm         = new StateMachine({
        init: 'A',
        transitions: [
          { name: 'step',  from: 'A', to: 'B' },
          { name: 'other', from: '*', to: 'X' }
        ],
        methods: {
          onBeforeStep: function() { return gate.promise; }
        }
      });

  process.on('unhandledRejection', onUnhandled)

  var result = fsm.step()

  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.other(), true, 'a new transition can be fired immediately')
  t.is(fsm.state, 'X')

  gate.reject(new Error('old hook failed'))

  return tick(50).then(function() {
    process.removeListener('unhandledRejection', onUnhandled)
    t.is(fsm.state, 'X', 'late rejection did not pollute the new transition')
    t.deepEqual(unhandled, [], 'no unhandled rejection was produced')
    return result
  }).then(function(value) {
    t.is(value, 'cancelled')
  })

})

//-------------------------------------------------------------------------------------------------

test('history records only transitions that actually commit', t => {

  var gate    = defer(),
      blocked = true,
      fsm     = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt',   from: 'solid',  to: 'liquid' },
          { name: 'freeze', from: 'liquid', to: 'solid'  }
        ],
        methods: {
          onBeforeMelt: function() { if (blocked) return gate.promise; }
        },
        plugins: [
          StateMachineHistory
        ]
      });

  t.deepEqual(fsm.history, [ 'solid' ])

  var result = fsm.melt()

  t.is(fsm.cancel(), 'cancelled')
  t.is(fsm.state, 'solid')
  t.deepEqual(fsm.history, [ 'solid' ], 'cancelled transition was not recorded')

  blocked = false
  t.is(fsm.melt(), true)
  t.is(fsm.state, 'liquid')
  t.deepEqual(fsm.history, [ 'solid', 'liquid' ], 'exactly one real commit was recorded')

  gate.resolve() // late resolution of the cancelled transition

  return tick(10).then(function() {
    t.is(fsm.state, 'liquid')
    t.deepEqual(fsm.history, [ 'solid', 'liquid' ], 'late resolution did not rewrite history')
    return result
  }).then(function(value) {
    t.is(value, 'cancelled')
  })

})

//-------------------------------------------------------------------------------------------------

test('history is preserved when the cancel comes after the commit', t => {

  var gate = defer(),
      fsm  = new StateMachine({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        methods: {
          onEnterLiquid: function() { return gate.promise; }
        },
        plugins: [
          StateMachineHistory
        ]
      });

  var result = fsm.melt()

  t.is(fsm.cancel(), 'too-late')

  gate.resolve()

  return result.then(function() {
    t.is(fsm.state, 'liquid')
    t.deepEqual(fsm.history, [ 'solid', 'liquid' ], 'one commit, one history entry')
  })

})

//-------------------------------------------------------------------------------------------------

test('factory instances cancel independently while both are waiting', t => {

  var gateA = defer(),
      gateB = defer(),
      FSM   = StateMachine.factory({
        init: 'solid',
        transitions: [
          { name: 'melt', from: 'solid', to: 'liquid' }
        ],
        data: function(gate) {
          return { gate: gate };
        },
        methods: {
          onBeforeMelt: function() { return this.gate && this.gate.promise; }
        }
      });

  var a = new FSM(gateA),
      b = new FSM(gateB);

  var resultA = a.melt(),
      resultB = b.melt();

  t.false(a.can('melt'))
  t.false(b.can('melt'))

  t.is(a.cancel(), 'cancelled')
  t.is(a.state, 'solid')
  t.false(b.can('melt'), 'b is still pending and unaffected')

  gateB.resolve()

  return resultB.then(function(value) {
    t.is(value, true)
    t.is(b.state, 'liquid')
    t.is(a.state, 'solid')
    gateA.resolve() // late resolution of a's abandoned hook promise
    return tick(10)
  }).then(function() {
    t.is(a.state, 'solid')
    t.is(b.state, 'liquid')
    return resultA
  }).then(function(value) {
    t.is(value, 'cancelled')
  })

})

//-------------------------------------------------------------------------------------------------

test('cancel on one factory instance does not affect others', t => {

  var FSM = StateMachine.factory({
    init: 'solid',
    transitions: [
      { name: 'melt', from: 'solid', to: 'liquid' }
    ]
  });

  var a = new FSM(),
      b = new FSM();

  t.is(a.cancel(), false)

  a.melt()
  t.is(a.state, 'liquid')
  t.is(b.state, 'solid')

  b.melt()
  t.is(b.state, 'liquid')

})

//-------------------------------------------------------------------------------------------------

test('transitions that are never cancelled keep their original behavior', t => {

  var fsm = new StateMachine({
    transitions: [
      { name: 'init',  from: 'none', to: 'A' },
      { name: 'step',  from: 'A',    to: 'B' },
      { name: 'halt',  from: 'B',    to: 'C' },
      { name: 'async', from: 'B',    to: 'D' }
    ],
    methods: {
      onBeforeHalt:  function() { return false; },
      onBeforeAsync: function() { return Promise.resolve(); }
    }
  });

  t.is(fsm.init(),  true,  'synchronous transition still returns true')
  t.is(fsm.step(),  true,  'synchronous transition still returns true')
  t.is(fsm.halt(),  false, 'transition cancelled by a hook returning false still returns false')
  t.is(fsm.state,   'B')

  var promise = fsm.async()
  t.is(typeof promise.then, 'function', 'asynchronous transition still returns a promise')

  return promise.then(function(value) {
    t.is(value, true)
    t.is(fsm.state, 'D')
    t.is(fsm.cancel(), false, 'nothing left to cancel once the transition completed')
  })

})

//-------------------------------------------------------------------------------------------------
