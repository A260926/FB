// Local-iteration harness: a Composition wired to an in-memory selection.
import "./dom-shim.mjs"
import Composition from "../.task-build/src/trix/models/composition.js"
import Document from "../.task-build/src/trix/models/document.js"

export function createComposition(initial = "") {
  let locationRange = [ { index: 0, offset: 0 }, { index: 0, offset: 0 } ]
  const selectionManager = {
    getLocationRange: () => locationRange,
    setLocationRange(range) { locationRange = range },
  }
  const composition = new Composition()
  composition.delegate = {
    getSelectionManager: () => selectionManager,
    compositionDidRequestChangingSelectionToLocationRange(range) { locationRange = range },
  }
  if (initial) {
    const doc = typeof initial === "string" ? Document.fromString(initial) : initial
    composition.setDocument(doc)
  }
  return composition
}

export { Composition, Document }
