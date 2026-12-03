import assert from "node:assert/strict"
import { createComposition, Document, Composition } from "./harness.mjs"
import Text from "../.task-build/src/trix/models/text.js"
import Block from "../.task-build/src/trix/models/block.js"
import Attachment from "../.task-build/src/trix/models/attachment.js"
import Editor from "../.task-build/src/trix/models/editor.js"
import UndoManager from "../.task-build/src/trix/models/undo_manager.js"
import { transformAnnotation } from "../.task-build/src/trix/models/position_transform.js"

let passed = 0
const ok = (cond, msg) => { assert.ok(cond, msg); passed++ }
const eq = (a, b, msg) => { assert.deepEqual(a, b, msg); passed++ }

function twoBlocks(left, right) {
  return new Document([
    new Block(Text.textForStringWithAttributes(left)),
    new Block(Text.textForStringWithAttributes(right)),
  ])
}

// 1. Endpoint insertion bias: before excludes, after absorbs.
{
  const c = createComposition("abcdef")
  c.setSelectedRange([2, 2])
  c.addAnnotation({ id: "a1", range: [2, 4], startBias: "before", endBias: "after" })
  c.insertString("X") // insert at 2
  eq(c.getAnnotationRange("a1"), [2, 5], "after-bias end absorbs, before-bias start stays")
  ok(c.document.getStringAtRange([2, 5]) === "Xcd", "range now wraps inserted text on the after end only")
}
{
  const c = createComposition("abcdef")
  c.setSelectedRange([2, 2])
  c.addAnnotation({ id: "a2", range: [2, 4], startBias: "after", endBias: "before" })
  c.insertString("X")
  // Insertion is before the end endpoint, so it shifts by one; bias only
  // applies to an insertion exactly at an endpoint.
  eq(c.getAnnotationRange("a2"), [3, 5], "after-bias start absorbs; earlier endpoint still shifts")
}

// Bias is decisive only for an insertion landing exactly on the endpoint.
{
  const c = createComposition("abcdef")
  c.addAnnotation({ id: "b1", range: [2, 4], startBias: "before", endBias: "before" })
  c.addAnnotation({ id: "b2", range: [2, 4], startBias: "after", endBias: "after" })
  c.setSelectedRange([4, 4])
  c.insertString("Z")
  eq(c.getAnnotationRange("b1"), [2, 4], "before-bias end keeps insertion outside")
  eq(c.getAnnotationRange("b2"), [2, 5], "after-bias end wraps the new character")
}

// 2. Plain replacement deletes selection then inserts.
{
  const c = createComposition("abcdef")
  c.setSelectedRange([1, 4])
  c.addAnnotation({ id: "r", range: [0, 6] })
  c.insertString("ZZ")
  eq(c.document.toString(), "aZZef\n", "replacement body")
  eq(c.getAnnotationRange("r"), [0, 5], "annotation spans whole new body after replacement")
}

// 3. Cross-block deletion contracts endpoint to deletion start.
{
  const c = createComposition(twoBlocks("ab", "cd"))
  // positions: a0 b1 \n2 | c3 d4 \n5
  c.setSelectedRange([1, 4])
  c.addAnnotation({ id: "x", range: [0, 5] })
  c.deleteInDirection("backward")
  ok(c.document.getBlockCount() === 1, "blocks merged after cross-block delete")
  eq(c.getAnnotationRange("x"), [0, 2], "end contracts to deletion start, not adjacent text")
  ok(c.document.getStringAtRange(c.getAnnotationRange("x")) === "ad", "remaining content is ad")
}

// 4. Both endpoints deleted -> detached, id retained, no silent re-anchor.
{
  const c = createComposition("abcdef")
  c.setSelectedRange([1, 5])
  c.addAnnotation({ id: "gone", range: [2, 4], note: "keep me" })
  c.deleteInDirection("backward")
  ok(c.annotationIsDetached("gone"), "annotation detached")
  const rec = c.getAnnotation("gone")
  eq(rec.id, "gone", "id retained")
  eq(rec.note, "keep me", "content retained on detached record")
  eq(c.getAnnotationRange("gone"), null, "no live range while detached")
  ok(!c.getActiveAnnotations().some((a) => a.id === "gone"), "not in active set")
  ok(c.getDetachedAnnotations().some((a) => a.id === "gone"), "present in detached set")
}

// 5. Attachment insertion counts as one unit and survives deletion.
{
  const c = createComposition("ab")
  c.setSelectedRange([1, 1])
  c.addAnnotation({ id: "att", range: [0, 2] })
  const attachment = new Attachment({ contentType: "image/png", filename: "x.png", content: "data" })
  c.insertAttachment(attachment)
  eq(c.document.getAttachments().length, 1, "attachment inserted")
  eq(c.getAnnotationRange("att"), [0, 3], "attachment is one document unit")
  // delete across the attachment
  c.setSelectedRange([0, 2])
  c.deleteInDirection("backward")
  eq(c.document.getAttachments().length, 0, "attachment removed by cross-attachment delete")
  eq(c.getAnnotationRange("att"), [0, 1], "range contracts to deletion start")
}

// 6. Move with identical text in two blocks must not re-anchor by string.
{
  const c = createComposition(twoBlocks("ab", "ab"))
  // "ab\nab\n": block0 units 0-1, block break 2; block1 units 3-4, block break 5.
  // Annotate the FIRST block's "ab"; a string search can't tell the two apart.
  c.addAnnotation({ id: "moved", range: [0, 2], startBias: "before", endBias: "after" })
  // A second annotation pins the stationary second block.
  c.addAnnotation({ id: "still", range: [3, 5], startBias: "before", endBias: "after" })
  c.setSelectedRange([5, 5])
  c.moveTextFromRange([0, 2])
  const doc = c.document.toString()
  eq(doc, "\nabab\n", "first block text dragged after the second block")
  // The moved annotation follows its units to the later position.
  const movedRange = c.getAnnotationRange("moved")
  eq(c.document.getStringAtRange(movedRange), "ab", "moved annotation still wraps ab")
  eq(movedRange, [3, 5], "moved annotation tracks the relocated units, not indexOf's first hit at 1")
  // The stationary annotation keeps the now-earlier occurrence.
  const stillRange = c.getAnnotationRange("still")
  eq(stillRange, [1, 3], "stationary annotation stays on its own units")
  ok(stillRange[0] !== movedRange[0], "the two identical-text annotations never fuse")
}

// 6b. Move leftward, including an endpoint inside the moved span.
{
  const c = createComposition("abcdef")
  c.addAnnotation({ id: "inner", range: [3, 5], startBias: "before", endBias: "after" })
  c.setSelectedRange([1, 1])
  c.moveTextFromRange([3, 5]) // move "de" to position 1
  eq(c.document.toString(), "adebcf\n", "leftward move body")
  eq(c.getAnnotationRange("inner"), [1, 3], "interior endpoints travel with moved units, no detach")
  ok(!c.annotationIsDetached("inner"), "a move never detaches")
}

// 7. Undo/redo restores body and annotation positions together.
{
  const c = createComposition("abcdef")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.setSelectedRange([2, 2])
  c.addAnnotation({ id: "u", range: [2, 4] })
  editor.recordUndoEntry("Typing")
  c.insertString("ZZ")
  eq(c.getAnnotationRange("u"), [2, 6], "post-edit range")
  editor.undo()
  eq(c.document.toString(), "abcdef\n", "undo restores body")
  eq(c.getAnnotationRange("u"), [2, 4], "undo restores annotation positions")
  editor.redo()
  eq(c.document.toString(), "abZZcdef\n", "redo restores edited body")
  eq(c.getAnnotationRange("u"), [2, 6], "redo restores transformed positions")
}

// 8. External content edit and deletion intent survive undo/redo.
{
  const c = createComposition("abcdef")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.setSelectedRange([3, 3])
  c.addAnnotation({ id: "ext", range: [1, 5], note: "v1" })
  editor.recordUndoEntry("Typing")
  c.insertString("Q")
  // application edits content AFTER the user edit
  editor.updateAnnotation("ext", { note: "v2", color: "blue" })
  editor.undo()
  const restored = editor.getAnnotation("ext")
  eq(restored.note, "v2", "external content preserved across undo")
  eq(restored.color, "blue", "new external field preserved across undo")
  eq(c.getAnnotationRange("ext"), [1, 5], "positions still roll back with undo")
  // application deletes after the edit; redo must not resurrect it
  editor.removeAnnotation("ext")
  editor.redo()
  eq(editor.getAnnotation("ext"), undefined, "tombstoned annotation is not resurrected by redo")
}

// 9. Detached annotation round-trips through undo as detached when both ends struck.
{
  const c = createComposition("abcdef")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.setSelectedRange([1, 5])
  c.addAnnotation({ id: "d", range: [2, 4] })
  editor.recordUndoEntry("Delete")
  c.deleteInDirection("backward")
  ok(editor.annotationIsDetached("d"), "detached by delete")
  editor.undo()
  eq(c.getAnnotationRange("d"), [2, 4], "undo re-attaches at original range")
  editor.redo()
  ok(editor.annotationIsDetached("d"), "redo re-marks detached")
}

// 10. Pure transform unit: never consults document text.
{
  const ann = { start: 3, end: 5, startBias: "before", endBias: "after" }
  const out = transformAnnotation(ann, [
    { type: "delete", start: 0, end: 2 },
    { type: "insert", position: 2, length: 4 },
  ])
  // delete [0,2): 3->1, 5->3 ; insert 4 units at 2: 1 stays (left of it), 3->7
  eq([out.start, out.end], [1, 7], "numeric transform independent of any string")
}

// 11. Annotation data is separate from the document model.
{
  const c = createComposition("abcdef")
  c.addAnnotation({ id: "sep", range: [1, 3], secret: 123 })
  ok(!JSON.stringify(c.document.toJSON()).includes("secret"), "document JSON has no annotation data")
  ok(!c.document.toString().includes("sep"), "document text has no annotation id")
}

// 12. Deleting exactly the annotated range detaches; deleting one end only
// contracts and stays attached.
{
  const c = createComposition("abcdef")
  c.setSelectedRange([2, 4])
  c.addAnnotation({ id: "exact", range: [2, 4] })
  c.deleteInDirection("backward")
  ok(c.annotationIsDetached("exact"), "exact-range deletion detaches both default-biased ends")
}
{
  const c = createComposition("abcdef")
  c.setSelectedRange([3, 4])
  c.addAnnotation({ id: "one", range: [2, 4] })
  c.deleteInDirection("backward")
  ok(!c.annotationIsDetached("one"), "single-end strike stays attached")
  eq(c.getAnnotationRange("one"), [2, 3], "contracts to deletion start")
}

// 13. Inserting a block break inside an annotation shifts the far endpoint and
// keeps the range attached across blocks.
{
  const c = createComposition("abcdef")
  c.addAnnotation({ id: "bb", range: [1, 5] })
  c.setSelectedRange([3, 3])
  c.insertBlockBreak()
  ok(c.document.getBlockCount() === 2, "split into two blocks")
  eq(c.getAnnotationRange("bb"), [1, 6], "block break is one counted unit, range now spans blocks")
  ok(!c.annotationIsDetached("bb"), "still attached across the block boundary")
}

// 14. AnnotationSet API validates input and exposes query helpers.
{
  const c = createComposition("abcdef")
  c.addAnnotation({ id: "q", range: [0, 2], label: "hi" })
  let threw = false
  try { c.addAnnotation({ range: [0, 1] }) } catch { threw = true }
  ok(threw, "missing stable id is rejected")
  threw = false
  try { c.addAnnotation({ id: "q", range: [0, 1] }) } catch { threw = true }
  ok(threw, "duplicate id is rejected")
  eq(c.getAnnotation("q").label, "hi", "content round-trips")
  c.updateAnnotation("q", { label: "ho" })
  eq(c.getAnnotation("q").label, "ho", "update changes content only")
  eq(c.getAnnotationRange("q"), [0, 2], "update never moves endpoints")
  c.removeAnnotation("q")
  eq(c.getAnnotation("q"), undefined, "remove drops the record")
}

// 15. Undo/redo of an attachment insertion keeps attachment-aware endpoints.
{
  const c = createComposition("ab")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.addAnnotation({ id: "au", range: [0, 2] })
  c.setSelectedRange([1, 1])
  editor.recordUndoEntry("Insert Attachment")
  c.insertAttachment(new Attachment({ contentType: "image/png", filename: "x.png", content: "d" }))
  eq(c.getAnnotationRange("au"), [0, 3], "attachment counted as one unit")
  editor.undo()
  eq(c.document.getAttachments().length, 0, "undo removes attachment")
  eq(c.getAnnotationRange("au"), [0, 2], "undo restores pre-attachment range")
  editor.redo()
  eq(c.document.getAttachments().length, 1, "redo restores attachment")
  eq(c.getAnnotationRange("au"), [0, 3], "redo re-applies the unit transform")
}

// 16. An annotation created after the undo snapshot is not wiped by undo.
{
  const c = createComposition("abcdef")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.setSelectedRange([1, 1])
  editor.recordUndoEntry("Typing") // snapshot taken before the annotation exists
  c.addAnnotation({ id: "late", range: [0, 2] })
  c.insertString("Y")
  editor.undo()
  eq(c.getAnnotation("late").id, "late", "annotation added after the snapshot survives undo")
}

// 17. Block-break merge deletion uses the actually removed unit (newline in
//    the following block), so an endpoint on it stays coherent.
{
  const c = createComposition(twoBlocks("ab", "cd"))
  // "ab\ncd\n": block break at 2. Place cursor right at the block break and
  // delete forward across it to merge blocks.
  c.addAnnotation({ id: "merge", range: [1, 4] })
  c.setSelectedRange([2, 2])
  c.deleteInDirection("forward")
  ok(c.document.getBlockCount() === 1, "forward delete across block break merges blocks")
  const r = c.getAnnotationRange("merge")
  ok(r && r[0] <= r[1], "range remains ordered after block-break deletion: " + JSON.stringify(r))
  ok(!c.annotationIsDetached("merge"), "merge deletion does not spuriously detach")
}

// 18. insertDocument into the single empty block replaces that block's unit.
{
  const c = createComposition("")
  // An annotation over the whole empty block covers the block-break unit that
  // is removed; with no surviving content it detaches rather than re-anchoring.
  c.addAnnotation({ id: "empty", range: [0, 1] })
  // A collapsed anchor at the start keeps at least one surviving boundary.
  c.addAnnotation({ id: "caret", range: [0, 0] })
  const doc = Document.fromString("hello")
  c.setSelectedRange([0, 0])
  c.insertDocument(doc)
  ok(c.document.toString().startsWith("hello"), "document inserted into empty editor")
  ok(c.annotationIsDetached("empty"), "whole-empty-block annotation detaches when its unit is replaced")
  // A collapsed anchor at the insertion point with default before/after biases
  // absorbs the inserted content (6 units: "hello\n") on both ends.
  const r = c.getAnnotationRange("caret")
  eq(r, [0, 6], "collapsed anchor absorbs inserted content per its biases")
  ok(!c.annotationIsDetached("caret"), "collapsed anchor stays attached")
}

// 19. insertBlockBreak at the very start still yields consistent ranges.
{
  const c = createComposition("abc")
  c.addAnnotation({ id: "zero", range: [0, 3] })
  c.setSelectedRange([0, 0])
  c.insertBlockBreak()
  eq(c.getAnnotationRange("zero"), [0, 4], "leading block break shifts the after-biased end only")
  ok(c.document.getBlockCount() === 2, "two blocks after leading break")
}

// 20. Tombstone survives an undo snapshot that predates the deletion.
{
  const c = createComposition("abcdef")
  const sm = c.delegate.getSelectionManager()
  const editor = new Editor(c, sm, {})
  c.addAnnotation({ id: "tomb", range: [1, 2] })
  editor.recordUndoEntry("Typing")
  c.setSelectedRange([2, 2])
  c.insertString("Z")
  editor.removeAnnotation("tomb")
  editor.undo()
  eq(editor.getAnnotation("tomb"), undefined, "tombstone still honored after undo")
}

console.log("NODE_LOGIC_OK:" + passed)
