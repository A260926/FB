---
'xstate': minor
---

Add an optional mailbox execution budget and a replaceable mailbox scheduler for cooperative event processing.

Actors that continuously send events to themselves could previously drain their entire mailbox in one synchronous turn, occupying the main thread for long chains. Set `mailboxBudget` to cap how many events a single flush processes; when the budget is spent with events remaining, the rest of the queue is handed back to the configured `mailboxScheduler` (or the actor clock's timer lane) and the next segment runs in a later host turn. A single event's transition and its synchronous actions are never split. Actors without `mailboxBudget` keep the existing fully synchronous drain behavior, and FIFO ordering is preserved across the yield boundary.

`ManualMailboxScheduler` (and `createManualMailboxScheduler`) is exported for tests that advance flush segments by hand without real timers:

```ts
import { createActor, createMachine, ManualMailboxScheduler } from 'xstate';

const scheduler = new ManualMailboxScheduler();
const actor = createActor(machine, {
  mailboxBudget: 2,
  mailboxScheduler: scheduler
});

actor.send({ type: 'CHAIN' }); // first segment processes at most 2 events
scheduler.runNext(); // advance exactly one more flush segment
```

Stopping an actor while a flush continuation is pending cancels the scheduled task and invalidates its generation, so leftover queued events can no longer run actions or emit inspection transitions after stop; a new actor with the same id never inherits the old mailbox's task.
