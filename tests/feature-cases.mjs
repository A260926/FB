// Browser regression for document annotations.
//
// Annotations are stored separately from the Trix document and point at a
// half-open range through two biased endpoints. Every endpoint is transformed
// through the same positional editing transaction as the document itself:
// characters, attachments and block breaks each count as one unit, and no text
// is ever located by searching for its string value.
//
// Imported modules come from the prepare-built tree (see task_support/prepare.mjs
// and task_support/baseline.html), where "trix/..." specifiers are already
// resolved to relative paths.
import Composition from "../.task-build/src/trix/models/composition.js"
import Document from "../.task-build/src/trix/models/document.js"
import Text from "../.task-build/src/trix/models/text.js"
import Block from "../.task-build/src/trix/models/block.js"
import Attachment from "../.task-build/src/trix/models/attachment.js"
import Editor from "../.task-build/src/trix/models/editor.js"
import { serializeToContentType } from "../.task-build/src/trix/core/serialization.js"

function twoBlocks(left, right) {
  return new Document([
    new Block(Text.textForStringWithAttributes(left)),
    new Block(Text.textForStringWithAttributes(right)),
  ])
}

// Composition drives a SelectionManager through its delegate; in the editor
// that is the real SelectionManager, here an in-memory stand-in exercising the
// same getLocationRange/setLocationRange contract.
function createComposition(initial) {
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
    composition.setDocument(typeof initial === "string" ? Document.fromString(initial) : initial)
  }
  return { composition, selectionManager }
}

export async function run(check) {
  // 1. Insertion bias at an endpoint: "before" keeps the new text outside,
  //    "after" absorbs it into the annotation.
  {
    const { composition: c } = createComposition("abcdef")
    c.setSelectedRange([4, 4])
    c.addAnnotation({ id: "beforeEnd", range: [2, 4], startBias: "before", endBias: "before" })
    c.addAnnotation({ id: "afterEnd", range: [2, 4], startBias: "before", endBias: "after" })
    c.insertString("Z")
    check(JSON.stringify(c.getAnnotationRange("beforeEnd")) === JSON.stringify([2, 4]),
      "before-biased endpoint does not wrap inserted text")
    check(JSON.stringify(c.getAnnotationRange("afterEnd")) === JSON.stringify([2, 5]),
      "after-biased endpoint wraps inserted text")
    check(c.document.getStringAtRange(c.getAnnotationRange("afterEnd")) === "cdZ",
      "the after-biased range really contains the new character")
  }

  // 2. The same distinction on the start endpoint.
  {
    const { composition: c } = createComposition("abcdef")
    c.setSelectedRange([2, 2])
    c.addAnnotation({ id: "beforeStart", range: [2, 4], startBias: "before", endBias: "after" })
    c.addAnnotation({ id: "afterStart", range: [2, 4], startBias: "after", endBias: "after" })
    c.insertString("Q")
    check(JSON.stringify(c.getAnnotationRange("beforeStart")) === JSON.stringify([2, 5]),
      "before-biased start stays put as text is inserted before it")
    check(JSON.stringify(c.getAnnotationRange("afterStart")) === JSON.stringify([3, 5]),
      "after-biased start absorbs the insertion and shifts by one")
  }

  // 3. Cross-attachment deletion: the attachment is one document unit; an
  //    endpoint covered by the deletion contracts to the deletion start.
  {
    const { composition: c } = createComposition("ab")
    c.setSelectedRange([1, 1])
    c.addAnnotation({ id: "att", range: [0, 2] })
    c.insertAttachment(new Attachment({ contentType: "image/png", filename: "x.png", content: "data" }))
    check(c.document.getAttachments().length === 1, "attachment inserted as a single unit")
    check(JSON.stringify(c.getAnnotationRange("att")) === JSON.stringify([0, 3]),
      "annotation grows by exactly one unit for the attachment")
    c.setSelectedRange([0, 2]) // covers the character and the attachment
    c.deleteInDirection("backward")
    check(c.document.getAttachments().length === 0, "cross-attachment deletion removes the attachment")
    check(JSON.stringify(c.getAnnotationRange("att")) === JSON.stringify([0, 1]),
      "endpoint contracts to the deletion start instead of latching onto nearby text")
  }

  // 4. A deletion covering both ends keeps the id but marks the annotation
  //    detached; it must never silently point at adjacent text.
  {
    const { composition: c } = createComposition("abcdef")
    c.setSelectedRange([1, 5])
    c.addAnnotation({ id: "gone", range: [2, 4], note: "preserved" })
    c.deleteInDirection("backward")
    check(c.annotationIsDetached("gone"), "annotation with both ends deleted is detached")
    check(c.getAnnotation("gone").id === "gone" && c.getAnnotation("gone").note === "preserved",
      "detached annotation retains its stable id and application content")
    check(c.getAnnotationRange("gone") === null, "a detached annotation exposes no live range")
    check(c.getDetachedAnnotations().some((a) => a.id === "gone"), "detached annotation is queryable")
  }

  // 5. Dragging text where the same word appears in two blocks: endpoints track
  //    the moved units positionally, never by re-searching the string.
  {
    const { composition: c } = createComposition(twoBlocks("ab", "ab"))
    // "ab\nab\n": annotate the FIRST block's "ab" (positions 0-2). A string
    // search for "ab" would always resolve to the earlier occurrence.
    c.addAnnotation({ id: "moved", range: [0, 2], startBias: "before", endBias: "after" })
    c.addAnnotation({ id: "still", range: [3, 5], startBias: "before", endBias: "after" })
    c.setSelectedRange([5, 5])
    c.moveTextFromRange([0, 2])
    check(c.document.toString() === "\nabab\n", "drag relocates the first block after the second")
    check(JSON.stringify(c.getAnnotationRange("moved")) === JSON.stringify([3, 5]),
      "moved annotation follows its units to [3,5], not the first indexOf match")
    check(JSON.stringify(c.getAnnotationRange("still")) === JSON.stringify([1, 3]),
      "stationary annotation stays bound to its own units")
    check(c.document.getStringAtRange(c.getAnnotationRange("moved")) === "ab",
      "the relocated annotation still wraps its own text")
  }

  // 6. Replacing a selection removes the covered units, then inserts; an
  //    annotation spanning the whole document re-spans the replacement.
  {
    const { composition: c } = createComposition("abcdef")
    c.setSelectedRange([1, 4])
    c.addAnnotation({ id: "rep", range: [0, 6], startBias: "before", endBias: "after" })
    c.insertString("ZZ")
    check(c.document.toString() === "aZZef\n", "replacement produces the expected body")
    check(JSON.stringify(c.getAnnotationRange("rep")) === JSON.stringify([0, 5]),
      "annotation re-spans the document after a replace transaction")
    check(c.document.getStringAtRange(c.getAnnotationRange("rep")) === "aZZef",
      "the re-spanned range covers the replacement text")
  }

  // 7. Cross-block deletion merges blocks and contracts a struck endpoint to
  //    the deletion start rather than snapping onto neighboring text.
  {
    const { composition: c } = createComposition(twoBlocks("ab", "cd"))
    // "ab\ncd\n": delete [1,4) across the block break.
    c.setSelectedRange([1, 4])
    c.addAnnotation({ id: "cross", range: [0, 5] })
    c.deleteInDirection("backward")
    check(c.document.getBlockCount() === 1, "cross-block deletion merges the two blocks")
    check(c.document.toString() === "ad\n", "the surviving units join into one block")
    check(JSON.stringify(c.getAnnotationRange("cross")) === JSON.stringify([0, 2]),
      "the far endpoint contracts to the deletion start")
    check(!c.annotationIsDetached("cross"), "one surviving end keeps the annotation attached")
  }

  // 8. Undo and redo restore both the body and that transaction's annotation
  //    positions through the UndoManager snapshot.
  {
    const { composition: c, selectionManager } = createComposition("abcdef")
    const editor = new Editor(c, selectionManager, {})
    c.setSelectedRange([2, 2])
    c.addAnnotation({ id: "hist", range: [2, 4] })
    editor.recordUndoEntry("Typing")
    c.insertString("ZZ")
    check(JSON.stringify(c.getAnnotationRange("hist")) === JSON.stringify([2, 6]),
      "positions transformed by the editing transaction")
    editor.undo()
    check(c.document.toString() === "abcdef\n", "undo restores the document body")
    check(JSON.stringify(c.getAnnotationRange("hist")) === JSON.stringify([2, 4]),
      "undo restores the annotation positions from the same snapshot")
    editor.redo()
    check(c.document.toString() === "abZZcdef\n", "redo restores the edited body")
    check(JSON.stringify(c.getAnnotationRange("hist")) === JSON.stringify([2, 6]),
      "redo re-applies the transformed annotation positions")
  }

  // 9. Application changes made after the user edit survive undo/redo, and a
  //    deletion intent (tombstone) is not resurrected by redo.
  {
    const { composition: c, selectionManager } = createComposition("abcdef")
    const editor = new Editor(c, selectionManager, {})
    c.setSelectedRange([3, 3])
    c.addAnnotation({ id: "ext", range: [1, 5], note: "v1" })
    editor.recordUndoEntry("Typing")
    c.insertString("Q")
    editor.updateAnnotation("ext", { note: "v2", color: "blue" }) // application edit
    editor.undo()
    const restored = editor.getAnnotation("ext")
    check(restored.note === "v2" && restored.color === "blue",
      "external content edits are not overwritten when positions roll back")
    check(JSON.stringify(c.getAnnotationRange("ext")) === JSON.stringify([1, 5]),
      "positions still roll back even while newer content is preserved")
    editor.removeAnnotation("ext") // application deletion intent
    editor.redo()
    check(editor.getAnnotation("ext") === undefined,
      "redo does not resurrect an annotation the application removed")
  }

  // 10. Annotation records are stored outside the document: exported HTML and
  //     document JSON carry no internal annotation data.
  {
    const { composition: c } = createComposition("abcdef")
    c.addAnnotation({ id: "secret-anno", range: [1, 3], secret: "internal-only" })
    const html = serializeToContentType(c.document, "text/html")
    check(!html.includes("secret-anno") && !html.includes("internal-only"),
      "exported body HTML contains no annotation records")
    check(!JSON.stringify(c.document.toJSON()).includes("internal-only"),
      "document JSON contains no annotation records")
    check(c.getAnnotationSet().getAnnotation("secret-anno").secret === "internal-only",
      "annotation data remains available from its separate store")
  }
}
