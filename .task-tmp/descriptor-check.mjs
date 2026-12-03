import assert from "node:assert/strict"
import "./dom-shim.mjs"
import Document from "../.task-build/src/trix/models/document.js"
import Text from "../.task-build/src/trix/models/text.js"
import Block from "../.task-build/src/trix/models/block.js"
import {
  changesForDocumentDeletion,
  changesForDocumentInsertion,
  changesForMove,
  changesForReplacement,
} from "../.task-build/src/trix/models/edit_changes.js"

let n = 0
const mk = (s) => Text.textForStringWithAttributes(s)
const docOf = (...parts) => new Document(parts.map((p) => new Block(mk(p))))

// Generic replay of numeric changes against a Document, so a descriptor is only
// correct if it reconstructs exactly what the real Document method produced.
function replay(doc, changes) {
  let d = doc
  for (const ch of changes) {
    if (ch.type === "delete") d = d.removeTextAtRange([ ch.start, ch.end ])
    else if (ch.type === "insert") d = d.insertTextAtRange(mk("x".repeat(ch.length)), ch.position)
    else if (ch.type === "move") {
      // insertPosition is on the post-removal axis; reconstruct Document's
      // single-block move by removing then reinserting the actual moved text.
      const movedText = doc.getDocumentAtRange([ ch.start, ch.end ]).getBlockAtIndex(0).getTextWithoutBlockBreak()
      d = doc.removeTextAtRange([ ch.start, ch.end ]).insertTextAtRange(movedText, ch.insertPosition)
    }
  }
  return d
}

const docs = [
  docOf("abc"),
  docOf("ab", "cd"),
  docOf("abc", "def", "gh"),
  docOf("", "x"),
  docOf("hello world"),
]

// Deletions
for (const doc of docs) {
  const len = doc.getLength()
  for (let s = 0; s < len; s++) {
    for (let e = s + 1; e <= len; e++) {
      const real = doc.removeTextAtRange([ s, e ])
      const got = replay(doc, changesForDocumentDeletion(doc, [ s, e ]))
      assert.equal(got.toString(), real.toString(), `delete [${s},${e}) on ${JSON.stringify(doc.toString())}`)
      n++
    }
  }
}

// Document-insertion descriptors are validated end-to-end through Composition
// (logic tests 18/19), because a faithful replay needs insertDocumentAtRange's
// block semantics rather than a generic text insertion. Here we only assert the
// descriptor's net unit delta matches the real result's length delta.
for (const doc of docs) {
  const len = doc.getLength()
  for (let p = 0; p <= len; p++) {
    const ins = docOf("ZZ")
    const real = doc.insertDocumentAtRange(ins, [ p, p ])
    const changes = changesForDocumentInsertion(doc, ins, [ p, p ])
    const delta = changes.reduce((acc, ch) =>
      acc + (ch.type === "insert" ? ch.length : 0) - (ch.type === "delete" ? ch.end - ch.start : 0), 0)
    assert.equal(doc.getLength() + delta, real.getLength(), `document-insert delta at ${p}`)
    n++
  }
}

// Moves (single block selections, the drag primitive) across block boundaries
for (const doc of docs) {
  const len = doc.getLength()
  for (let s = 0; s < len; s++) {
    for (let e = s + 1; e <= len; e++) {
      // keep source within one block to exercise the single-block "move" path
      const sl = doc.locationFromPosition(s)
      const el = doc.locationFromPosition(e === len ? len - 1 : e)
      if (sl.index !== el.index) continue
      for (let dest = 0; dest <= len; dest++) {
        if (s <= dest && dest <= e) continue
        let real
        try { real = doc.moveTextFromRangeToPosition([ s, e ], dest) } catch { continue }
        const changes = changesForMove(doc, [ s, e ], dest)
        const got = replay(doc, changes)
        assert.equal(got.toString(), real.toString(),
          `move [${s},${e}) -> ${dest} on ${JSON.stringify(doc.toString())} changes=${JSON.stringify(changes)}`)
        n++
      }
    }
  }
}

// Replacement descriptors: reconstruct length change
{
  const doc = docOf("abcdef")
  for (const [ s, e, ins ] of [ [ 1, 4, 2 ], [ 2, 2, 3 ], [ 0, 6, 1 ] ]) {
    const changes = changesForReplacement([ s, e ], ins)
    const got = replay(doc, changes)
    const expectedLen = doc.getLength() - (e - s) + ins
    assert.equal(got.getLength(), expectedLen, `replacement length [${s},${e})+${ins}`)
    n++
  }
}

console.log("DESCRIPTOR_RECONSTRUCTION_OK:" + n)
