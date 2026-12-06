---
"preact-iso": minor
---

Add an opt-in `focusRestoration` prop to the History API `LocationProvider` for keyboard navigation. Controls marked with `data-iso-focus-key` are remembered per history entry and restored on back/forward, while leaf pages mark their initial landing with `data-iso-focus-default`. Restoration waits for the whole matched branch (including nested lazy routes), yields to active user focus, validates targets (removed/hidden/disabled/`inert`), and uses `focus({ preventScroll: true })`. The Navigation API entry is unchanged.
