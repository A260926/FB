# Update Transactions for ReactiveElement

## Why

A property panel or other orchestration code often changes several components
in one user action — for example a parent form's theme/density and a child
input's value at the same time. With the default microtask scheduling each
component schedules its own update independently:

- intermediate values written while computing the final state can reach a
  component's `willUpdate`/`update`;
- a child that derives presentation from a parent can update *before* the
  parent and observe a stale value;
- there is no single point at which all affected components have converged.

Update transactions add an **opt-in** batching layer on top of the existing
reactive update cycle. They change nothing when not used.

## Public API

```ts
import {ReactiveElement} from '@lit/reactive-element';

await ReactiveElement.runInUpdateTransaction(() => {
  parentForm.theme = 'dark';
  parentForm.density = 'compact';
  childInput.value = 'Grace Hopper';
});
```

The second, optional argument is a scheduler:

```ts
type UpdateTransactionScheduler = (
  performUpdates: () => Promise<void>
) => void | Promise<void>;

// Defer every coordinated pass to the next animation frame.
ReactiveElement.runInUpdateTransaction(edit, async (perform) => {
  await new Promise((resolve) => requestAnimationFrame(() => resolve()));
  await perform();
});
```

The scheduler receives a `performUpdates` function and must eventually call
and await it. It may be invoked more than once for one transaction when an
update re-requests another update from inside the lifecycle; each invocation
runs one parent-to-child pass.

## Accumulation and commit

While the outermost transaction is open:

1. reactive property setters and `requestUpdate()` still run their normal
   change detection (`hasChanged`, reflection bookkeeping,
   `_$changedProperties` coalescing), but they **do not enqueue an update**;
2. each element that accumulates a change becomes a *participant*;
3. property values themselves are assigned immediately — transactions are not
   a snapshot or a rollback.

When the outermost callback returns (or its returned promise settles), the
transaction commits:

1. participants are sorted so ancestors always precede descendants (unrelated
   elements keep first-participation order);
2. each pass drives the elements through their **normal**
   `__enqueueUpdate` → `scheduleUpdate` → `performUpdate` machinery, so
   `shouldUpdate`, `willUpdate`, `update`, `firstUpdated`, `updated`,
   controllers and reflection all behave exactly as usual;
3. a child therefore reads the parent's **final transaction value** at its own
   update time;
4. passes repeat until every participant has converged, including updates
   re-requested from inside the lifecycle.

## Nesting

Transactions may be nested. Nested calls reuse the outermost transaction and
only accumulate into it; the commit happens once, when the outermost frame and
every nested frame have unwound. Sibling transactions started in the same
synchronous tick (without one being lexically inside the other's callback) are
independent and commit independently.

A nested callback may safely `await` an enclosing transaction's returned
promise; because the returned promise settles when the callback settles and the
commit is *released* (not necessarily finished), this cannot deadlock.

## Errors are not rollbacks

If a callback throws:

- every property already assigned keeps its value;
- the transaction still leaves the stack and its participants still converge
  through the coordinated commit / their normal update chain;
- the original error is rethrown to the caller of
  `runInUpdateTransaction`.

If a custom scheduler itself throws, the commit runs the pass directly so no
element is stranded, remembers the failure, and the scheduler error rejects
the participating elements' `updateComplete`. Element update errors always
surface through the element's own `updateComplete`, exactly as without
transactions.

## `updateComplete`

`updateComplete` requested while an element participates in a transaction
waits for the **last** transaction the element has joined, and then for the
element's own update promise:

- reading it while the transaction is open attaches to that transaction's
  completion rather than resolving against an already-settled update;
- sequential transactions are awaited in order;
- the boolean result still reflects the standard semantics (`false` when an
  update triggered another update, `true` when fully converged).

## Interaction with the normal update cycle

- **Default behavior is unchanged.** Without an active transaction everything
  still schedules on the existing microtask rules.
- An element that already has an update queued or running when it joins a
  transaction is never blocked: the in-flight chain processes the
  transactional changes, and the commit only drains whatever remains.
- Re-requests made from inside `willUpdate`/`update`/`updated` converge inside
  the commit via follow-up passes; the ancestor chain is drained before
  descendants run.
- Disconnect/reconnect and first connection during a transaction follow the
  same convergence rules; the constructor's initial update and
  `enableUpdating` handling are untouched.

## Bookkeeping (internal)

The implementation adds three internal members to `ReactiveElement` (all
prefixed `_$` and stripped from public `.d.ts` output):

- `_$pendingTransactions`: open transactions currently accumulating changes
  for the element;
- `_$joinedTransactions`: transactions whose commit the element is waiting on,
  in order;
- `_$isPerformingUpdate`: true for the synchronous duration of
  `performUpdate`, used to keep a transaction from blocking an in-flight update.

Module-level state is limited to the transaction stack and the default
scheduler; there is no global element registry beyond the per-transaction
participant sets.
