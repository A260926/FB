---
'focus-trap': minor
---

Add `trap.migrate(containerElements, options?)` for moving an already-active trap's containers between same-origin documents (for example, moving an open tool panel from the main document into an iframe, or between two iframes) without destroying and recreating the trap.

Migration suspends the old document's listeners synchronously, switches listener attachment, active-element queries, selector resolution, and the mutation observer to the containers' new owner document, and resumes after the optional `checkCanFocusTrap` gate settles. All containers must belong to one document; mixed-document input throws synchronously before any state changes. A migration superseded by another migration, cancelled by `deactivate()`, or invalidated by its target document being unloaded never reinstalls listeners or steals focus when its wait settles. Nested `trapStack` pause/resume relationships are preserved.

Deactivation still returns focus to the original connected trigger; when that trigger's document was unloaded, the new `returnFocusFallback` option (creation, `migrate()`, or `deactivate()`) provides an explicit focus target. The existing same-document API is unchanged. A demo with two real same-origin iframes (`docs/#demo-migration`) and Jest/Cypress coverage for migration, cancellation, gate ordering, and stack restoration are included.
