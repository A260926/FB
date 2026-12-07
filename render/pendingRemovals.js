"use strict"

// Index of component vnodes whose `onbeforeremove` hook returned an explicit,
// cancellable departure descriptor (`{finished, cancel}`), keyed by the DOM
// parent they are still attached to while their exit animation runs. Only
// these departures can be reclaimed; a plain `Promise` (or no return value)
// keeps the original, non-revocable semantics.
module.exports = new WeakMap
