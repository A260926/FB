---
'tabbable': minor
---

Add a lifecycle-aware navigation index: `createTabbableIndex(container, options)` (also available as `tabbable.createIndex` / `tabbable.createNavigationIndex`) with `next()`, `previous()`, `refresh()` and `dispose()`. The index returns the original DOM nodes in the exact order of a full `tabbable()` query and incrementally tracks mutations via `MutationObserver` scoped per collection root plus `slotchange` listeners, batching same-round changes and avoiding re-collection of unaffected shadow subtrees.
