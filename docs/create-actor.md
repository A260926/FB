---
title: Create actors
description: Create and start an actor from actor logic.
---

`createActor(...)` creates an actor from actor logic, such as a state machine.

```ts
import { createActor, createMachine } from 'xstate';

const machine = createMachine({
  initial: 'active',
  states: { active: {} }
});

const actor = createActor(machine);
actor.start();
```

An actor does not process events until it starts. Subscribe before `start()` when the subscriber must receive the initial snapshot; a subscriber added afterwards only sees later snapshots.

```ts
actor.subscribe((snapshot) => console.log(snapshot.value));
actor.start();
actor.send({ type: 'next' });
```

Create a separate actor for each running instance. The same machine can run one actor per browser tab, order or uploaded file.

## Actor options

```ts
const actor = createActor(machine, { input: { userId: 'u_1' } });
```

| Option | Type | Description |
| --- | --- | --- |
| `id` | `string` | Custom identifier for this actor. |
| `input` | input of the logic | [Input](input-output.md) passed to the logic when it starts. |
| `simulate` | `boolean` | Set to `true` to enable [simulated child completion](testing.md#simulate-child-completion). |
| `inspect` | function or observer | Receives [inspection](inspection.md) events for the whole system. Ignored on child actors. |
| `onRejectedEvent` | `(rejection) => void` | Dead-letter hook for events rejected at the delivery boundary. Registers a `system.onRejectedEvent` listener; see [dead letters](systems.md#dead-letters). Ignored on child actors. |
| `onUnhandledEvent` | `(event, snapshot) => void` | Called when this state machine actor receives an event that no transition handles. Internal lifecycle and actor stop events are not reported. Unhandled public sends are reported even with `xstate.*` names, except reserved lifecycle events rejected at delivery. Applies to this actor only, including a child actor; children do not inherit it. See [unhandled events](transitions.md#unhandled-events). |
| `clock` | `{ setTimeout, clearTimeout, now? }` | Controls [delays](delays.md) and [timeouts](timeouts.md). Use `SimulatedClock` in [tests](testing.md). |
| `mailboxBudget` | `number` | Max events processed per mailbox flush before yielding the remainder to the scheduler. Unset drains the queue synchronously (default). See [mailbox budget](#mailbox-execution-budget). |
| `mailboxScheduler` | `MailboxScheduler` | Replaceable scheduler for flush continuations when `mailboxBudget` is set. Defaults to the clock's timer lane. Use `ManualMailboxScheduler` in tests. |
| `logger` | `(...args) => void` | Used by `log(...)` actions. Defaults to `console.log`. |
| `registryKey` | `string` | Registers the actor in the [system](systems.md) under this key. |
| `src` | `string` or actor logic | The source of the logic, used by inspectors and persistence. |

`inspect` and `onRejectedEvent` are system-wide: only the options of the root actor (an actor created without `parent`) apply. Passing them to an actor created with `parent` has no effect; the root's inspector and rejection listeners already observe every child. `onUnhandledEvent` is per actor and works on a child actor.

To start an actor from a [persisted snapshot](persistence.md), use `restoreActor(logic, persistedSnapshot, options?)` from `xstate/persist` instead of `createActor`. It accepts the same options except `input`.

There is no `systemId` option in v6. Use `registryKey`, which is typed against the machine's system registry.

The `parent` option was removed. Passing it to `createActor` throws. Create child actors through `invoke`, `spawn`, or `enq.spawn`.

## Custom clocks

<!-- Clock and ActorOptions.clock from packages/core/src/system.ts and packages/core/src/types.ts -->

Provide `clock` to control delayed events and transitions. `setTimeout` and
`clearTimeout` are required. Add `now()` when persisting and restoring timers so
XState calculates remaining delays from the same time source.

```ts
const actor = createActor(machine, {
  clock: {
    now: () => currentTime,
    setTimeout: (callback, delay) => schedule(callback, delay),
    clearTimeout: (handle) => cancel(handle)
  }
});
```

## Mailbox execution budget

Actors queue incoming events in a mailbox and process them one at a time. By
default, one flush drains the entire queue synchronously, including events the
actor sends to itself while processing — a long self-send chain can therefore
keep the main thread busy for a long time.

Set `mailboxBudget` to cap how many events a single flush processes:

```ts
const actor = createActor(machine, {
  mailboxBudget: 5
});
```

When the budget is spent and events remain, the mailbox schedules its next
flush through `mailboxScheduler` (or the actor [`clock`](#custom-clocks) timer
lane, a zero-delay task by default) and returns control to the host. The next
segment runs in a later host turn, so the browser can paint and run other
work between segments.

The budget is checked only between events: one event's state transition and
its synchronous actions always run to completion as one atomic unit and are
never cut in half. FIFO order is preserved across the yield boundary — events
already queued when a segment yields are processed before events that arrive
while the next flush is waiting.

Actors without `mailboxBudget` keep the original fully synchronous behavior.
The budget and scheduler configured on the root actor are inherited by
actors it spawns or invokes in the same system unless those actors declare
their own.

### Custom mailbox schedulers

A scheduler implements `schedule(flush)` (returning an opaque handle) and
`cancel(handle)`:

```ts
import type { MailboxScheduler } from 'xstate';

// A scheduler that yields to a host macrotask between segments.
const scheduler: MailboxScheduler = {
  schedule: (flush) => setTimeout(flush, 0),
  cancel: (handle) => clearTimeout(handle)
};

const actor = createActor(machine, {
  mailboxBudget: 2,
  mailboxScheduler: scheduler
});
```

A bare `(flush) => void` function (optionally returning a cancellation
callback) and scheduler objects without `cancel` are also accepted; the
mailbox's generation guard makes a stale continuation a no-op even if the
scheduler cannot remove a queued task.

### Testing with a manual scheduler

`ManualMailboxScheduler` queues flush continuations and advances them only
when you ask, so budgeted segments can be asserted after each step without
real timers or sleeps:

```ts
import { createActor, createMachine, ManualMailboxScheduler } from 'xstate';

const scheduler = new ManualMailboxScheduler();
const actor = createActor(machine, {
  mailboxBudget: 2,
  mailboxScheduler: scheduler
});

actor.start();
actor.send({ type: 'CHAIN' });
// The send call ran the first segment: at most 2 events processed.
expect(actor.getSnapshot().context.count).toBe(2);

scheduler.runNext(); // run exactly one more flush segment
expect(actor.getSnapshot().context.count).toBe(4);

scheduler.runAll(); // drain every remaining segment
```

Stopping an actor while its next flush is pending cancels the scheduled task
and invalidates the continuation, so queued events can no longer run actions
or emit `@xstate.transition` inspection events after stop. A new actor with
the same id never inherits the previous incarnation's scheduled task.

## Actor members

| Member | Description |
| --- | --- |
| `start()` | Starts the actor and emits the initial snapshot. Calling it on a running actor is a no-op. Actors are single-use: calling it after `stop()` throws; create a new actor with `createActor()` instead. |
| `stop()` | Stops the actor, its children and its timers, and completes observers. |
| `send(event)` | Sends an event to the actor. |
| `trigger` | Typed per-event shorthand for `send(...)`, e.g. `actor.trigger.submit()`. See [TypeScript](typescript.md). |
| `subscribe(observer)` | Observes [snapshots](snapshots.md). |
| `on(type, handler)` | Listens for [emitted events](emitted-events.md). Use `'*'` for all of them. |
| `select(selector, equalityFn?)` | Returns a readable of a derived value. See [selectors](selectors.md). |
| `getSnapshot()` | Reads the current snapshot synchronously. |
| `getPersistedSnapshot(options?)` | Returns the serializable internal state. Pass `{ embedChildren: false }` to reference children by address instead of embedding their state. See [persistence](persistence.md). |
| `system` | The [actor system](systems.md) this actor belongs to. |
| `sessionId` | Unique session id, assigned per running actor. A new one is assigned on every restore. |
| `address` | The actor's logical address: the `/`-joined path of actor ids from the root, e.g. `order/worker:0`. Unlike `sessionId`, it is stable across persistence and restore. |
| `id` | The actor's id. |
| `src` | The logic this actor was created from. |
| `ref` | The `ActorRef` view of this actor, safe to pass around. |
| `options` | The resolved options this actor was created with. |
| `clock` | The clock in use. |

## Subscribing

`subscribe(...)` accepts a function or an observer object, and returns a subscription with `unsubscribe()`. All observers are unsubscribed when the actor stops.

```ts
const subscription = actor.subscribe({
  next: (snapshot) => render(snapshot),
  error: (error) => reportError(error),
  complete: () => console.log('Done')
});

subscription.unsubscribe();
```

`complete` runs when the actor reaches a final state or is stopped. `error` runs when the actor errors. Subscribing to an already-finished actor calls `complete` or `error` immediately.

Every processed event notifies subscribers, including an event that takes no transition. In that case subscribers receive the same snapshot object as before, so a reference check is enough to skip re-rendering.

## Errors

An error thrown in a transition function, action or invoked actor moves the actor to an `error` snapshot and stops it, including its children and their timers and subscriptions. Handle it with the `error` observer, or with an `onError` transition inside the machine (see [lifecycle and errors](lifecycle-and-errors.md)).

```ts
actor.subscribe({
  error: (error) => showFailure(error)
});
```

An unrecovered root error is reported to the host's unhandled error channel if any non-passive subscriber lacks an `error` handler, or if there are no such subscribers. Having another subscriber with an `error` handler does not suppress a report caused by a subscriber without one. The report is deferred by one macrotask; a new subscription with an `error` handler before then suppresses it. Child actors report their errors to their parent instead. See [error precedence](lifecycle-and-errors.md#error-precedence).

## TypeScript

Use `ActorRefFrom` to get the actor reference type for actor logic.

```ts
import type { ActorRefFrom } from 'xstate';

type MachineActor = ActorRefFrom<typeof machine>;
```

## Create actor cheatsheet

```ts
const actor = createActor(logic, {
  id: 'checkout',
  input: { userId },
  inspect: (event) => console.log(event),
  registryKey: 'checkout'
});

const subscription = actor.subscribe({
  next: (snapshot) => console.log(snapshot.value),
  error: (error) => console.error(error),
  complete: () => console.log('done')
});

actor.on('notification', (event) => toast(event.message));
actor.start();
actor.send({ type: 'next' });
actor.getSnapshot();
actor.getPersistedSnapshot();
subscription.unsubscribe();
actor.stop();
```
