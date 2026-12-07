---
'@lit/reactive-element': minor
---

Adds an opt-in update transaction API, `ReactiveElement.runInUpdateTransaction()`,
that batches reactive property assignments and `requestUpdate()` calls across
parent and child components. While the outermost transaction is open, changes
only accumulate; on commit, participating elements update together in
parent-to-child order so a child observes the parent's final transaction value
rather than an intermediate one. Transactions are nestable, never roll back
assigned properties when a callback throws, integrate with `updateComplete`,
and leave the default microtask scheduling unchanged when unused.
