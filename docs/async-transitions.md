# Asynchronous Transitions

> You should be familiar with the state machine [Lifecycle Events](lifecycle-events.md) before reading this article.

Sometimes, you need to execute some asynchronous code during a state transition and ensure the new
state is not entered until your code has completed. A good example of this is when you transition
out of a state and want to gradually fade a UI component away, or slide it off the screen, and
don't want to transition to the next state until after that animation has completed.

You can achieve this by returning a [Promise](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Promise)
object from any of the [Lifecycle Events](lifecycle-events.md).

Returning a Promise from a lifecycle event will cause the lifecycle for that transition to
pause. It can be continued by resolving the promise, or cancelled by rejecting the promise.

For example (using jQuery effects):

```javascript
  var fsm = new StateMachine({

    init: 'menu',

    transitions: [
      { name: 'play', from: 'menu', to: 'game' },
      { name: 'quit', from: 'game', to: 'menu' }
    ],

    methods: {

      onEnterMenu: function() {
        return new Promise(function(resolve, reject) {
          $('#menu').fadeIn('fast', resolve)
        })
      },

      onEnterGame: function() {
        return new Promise(function(resolve, reject) {
          $('#game').fadeIn('fast', resolve)
        })
      },

      onLeaveMenu: function() {
        return new Promise(function(resolve, reject) {
          $('#menu').fadeOut('fast', resolve)
        })
      },

      onLeaveGame: function() {
        return new Promise(function(resolve, reject) {
          $('#game').fadeOut('fast', resolve)
        })
      }
    }

  })
```

> Be sure that you always resolve (or reject) your Promise eventually, otherwise the state
  machine will be stuck forever within that pending transition.

## Cancelling a Pending Transition

Instead of waiting for a returned Promise to settle, the caller can explicitly cancel the
pending transition at any time by calling `cancel()` on the state machine:

```javascript
  var fsm = new StateMachine({
    init: 'menu',
    transitions: [
      { name: 'play', from: 'menu', to: 'game' }
    ],
    methods: {
      onLeaveMenu: function() {
        return new Promise(function(resolve, reject) {
          $('#menu').fadeOut('slow', resolve)
        })
      }
    }
  })

  var result = fsm.play()   // transition is now pending on the fadeOut promise
  fsm.cancel()              // ... but we changed our mind
```

`cancel()` returns one of:

 * `'cancelled'` - the transition was cancelled **before** its state was committed. The
   state machine keeps its original state, no further lifecycle events for that transition
   are fired, and the promise returned by the original transition call resolves with the
   value `'cancelled'`. Side effects already produced by earlier lifecycle events are **not**
   rolled back automatically.
 * `'too-late'` - the transition had already committed its new state (the `onEnter`/`onAfter`
   phase). The transition is left to run to completion and the state is **not** reverted.
 * `false` - there was no transition in progress, so nothing was cancelled.

A cancelled state machine is immediately ready to accept a new transition - you do not need
to wait for the abandoned Promise to settle. If that abandoned Promise later resolves or
rejects, it is ignored: it cannot disturb a newer transition, and its rejection will never
surface as an unhandled rejection.

While a transition is pending, firing another transition still raises the usual
`transition is invalid while previous transition is still in progress` exception - cancel
the pending transition first if you want to replace it.
