// Standalone Node tests for convertSelectedList. Run with:
//   node --test test/convert-selected-list.test.mjs
import {describe, it} from "node:test"
import assert from "node:assert/strict"
import {EditorState, TextSelection, NodeSelection} from "prosemirror-state"
import {Schema} from "prosemirror-model"
import {schema as basicSchema} from "prosemirror-schema-basic"
import {builders, schema, doc, p, ul, ol, li, img, em, hr} from "prosemirror-test-builder"
import {addListNodes, convertSelectedList} from "prosemirror-schema-list"

// Find the position span of the first text node with the given content.
function textRange(docNode, text) {
  let found = null
  docNode.nodesBetween(0, docNode.content.size, (node, pos) => {
    if (!found && node.isText && node.text == text) found = {start: pos, end: pos + node.text.length}
  })
  if (!found) throw new Error("text not found: " + JSON.stringify(text))
  return found
}

// Find the position of the first node of the given type name.
function nodePosition(docNode, typeName) {
  let found = null
  docNode.nodesBetween(0, docNode.content.size, (node, pos) => {
    if (!found && node.type.name == typeName) found = pos
  })
  if (found == null) throw new Error("node not found: " + typeName)
  return found
}

function textState(docNode, anchor, head = anchor, options = {}) {
  let $anchor = docNode.resolve(anchor)
  let selection
  if (options.reverse)
    selection = new TextSelection(docNode.resolve(head), $anchor)
  else if (head == anchor)
    selection = new TextSelection($anchor)
  else
    selection = new TextSelection($anchor, docNode.resolve(head))
  return EditorState.create({doc: docNode, selection, storedMarks: options.storedMarks})
}

// Run a conversion, counting dispatched transactions and returning the
// resulting state.
function runCommand(state, typeName, nodesSchema = schema) {
  let transactions = 0
  let command = convertSelectedList(nodesSchema.nodes[typeName])
  let ok = command(state, tr => {
    transactions++
    state = state.apply(tr)
  })
  return {ok, transactions, state}
}

function query(state, typeName, nodesSchema = schema) {
  return convertSelectedList(nodesSchema.nodes[typeName])(state)
}

// Short-name builders for a custom schema (node names are full names).
function customBuilders(nodesSchema) {
  let b = builders(nodesSchema)
  return {
    doc: b.doc, p: b.paragraph, ul: b.bullet_list, ol: b.ordered_list, li: b.list_item
  }
}

describe("convertSelectedList", () => {
  it("converts a selection spanning paragraphs and both list types", () => {
    let d = doc(p("alpha"), ol(li(p("one")), li(p("two"))), ul(li(p("three"))), p("beta"))
    let anchor = textRange(d, "alpha").start + 1
    let head = textRange(d, "three").start + 2
    let state = textState(d, anchor, head)

    let queryOk = query(state, "bullet_list")
    let result = runCommand(state, "bullet_list")
    assert.equal(queryOk, true)
    assert.equal(result.ok, true)
    assert.equal(result.transactions, 1)
    result.state.doc.check()

    let expected = doc(ul(li(p("alpha")), li(p("one")), li(p("two")), li(p("three"))), p("beta"))
    assert.ok(result.state.doc.eq(expected))

    // The selection stays on the same text offsets, in the same direction.
    let nextAnchor = textRange(result.state.doc, "alpha").start + 1
    let nextHead = textRange(result.state.doc, "three").start + 2
    assert.equal(result.state.selection.anchor, nextAnchor)
    assert.equal(result.state.selection.head, nextHead)
  })

  it("starts a new ordered list at 1 when the first block is a paragraph", () => {
    let d = doc(p("alpha"), ul(li(p("one"))))
    let state = textState(d, textRange(d, "alpha").start, textRange(d, "one").end)
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    let list = result.state.doc.child(0)
    assert.equal(list.type.name, "ordered_list")
    assert.equal(list.attrs.order, 1)
    assert.equal(list.childCount, 2)
  })

  it("keeps numbering of unselected list fragments when converting middle items", () => {
    let d = doc(ol({order: 7}, li(p("A")), li(p("B")), li(p("C")), li(p("D"))))
    let state = textState(d, textRange(d, "B").start, textRange(d, "C").end)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()

    let expected = doc(ol({order: 7}, li(p("A"))),
                       ul(li(p("B")), li(p("C"))),
                       ol({order: 10}, li(p("D"))))
    assert.ok(result.state.doc.eq(expected))
    assert.equal(result.state.doc.child(0).attrs.order, 7)
    assert.equal(result.state.doc.child(2).attrs.order, 10)
  })

  it("numbers a new ordered list from the displayed number of its first item", () => {
    // Give ordered lists an extra attribute. The source list uses a
    // non-default value, so the new (default-attribute) list cannot
    // merge back into the surviving source fragments: its starting
    // order is therefore observable directly.
    let withLists = addListNodes(basicSchema.spec.nodes, "paragraph block*", "block")
    let nodes = withLists.update("ordered_list", Object.assign({}, withLists.get("ordered_list"), {
      attrs: {order: {default: 1}, kind: {default: "n"}},
      parseDOM: [{tag: "ol", getAttrs(dom) {
        return {order: dom.hasAttribute("start") ? +dom.getAttribute("start") : 1, kind: "n"}
      }}],
      toDOM(node) {
        return node.attrs.order == 1 ? ["ol", 0] : ["ol", {start: node.attrs.order}, 0]
      }
    }))
    let custom = new Schema({nodes, marks: basicSchema.spec.marks})
    let b = customBuilders(custom)
    let d = b.doc(b.ol({order: 7, kind: "x"},
                       b.li(b.p("A")), b.li(b.p("B")), b.li(b.p("C")), b.li(b.p("D"))))
    let state = textState(d, textRange(d, "B").start, textRange(d, "C").end)
    let result = runCommand(state, "ordered_list", custom)
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.equal(result.state.doc.childCount, 3)
    let middle = result.state.doc.child(1)
    assert.equal(middle.type.name, "ordered_list")
    assert.equal(middle.attrs.order, 8)
    assert.equal(middle.attrs.kind, "n")
    assert.equal(middle.childCount, 2)
    assert.equal(middle.child(0).textContent, "B")
    assert.equal(middle.child(1).textContent, "C")
    // Source fragments keep their kind and numbering.
    assert.equal(result.state.doc.child(0).attrs.kind, "x")
    assert.equal(result.state.doc.child(0).attrs.order, 7)
    assert.equal(result.state.doc.child(2).attrs.order, 10)
  })

  it("merges with mergeable target-type neighbors on both sides", () => {
    let d = doc(ul(li(p("left"))), p("middle"), ul(li(p("right"))))
    let state = textState(d, textRange(d, "middle").start, textRange(d, "middle").end)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.equal(result.state.doc.childCount, 1)
    let expected = doc(ul(li(p("left")), li(p("middle")), li(p("right"))))
    assert.ok(result.state.doc.eq(expected))
  })

  it("merges ordered lists only when the numbering continues, on both sides", () => {
    let d = doc(ol({order: 5}, li(p("X")), li(p("Y"))), p("middle"), ol({order: 8}, li(p("Z"))))
    let state = textState(d, textRange(d, "Y").start, textRange(d, "middle").end)
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.equal(result.state.doc.childCount, 1)
    let list = result.state.doc.child(0)
    assert.equal(list.attrs.order, 5)
    assert.deepEqual(
      Array.from({length: list.childCount}, (_, i) => list.child(i).textContent),
      ["X", "Y", "middle", "Z"]
    )
  })

  it("does not merge ordered neighbors whose numbering does not continue", () => {
    let d = doc(ol({order: 5}, li(p("X"))), p("middle"), ol({order: 99}, li(p("Z"))))
    let state = textState(d, textRange(d, "middle").start, textRange(d, "middle").end)
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.equal(result.state.doc.childCount, 3)
    assert.equal(result.state.doc.child(0).attrs.order, 5)
    assert.equal(result.state.doc.child(1).attrs.order, 1)
    assert.equal(result.state.doc.child(2).attrs.order, 99)
  })

  it("does not merge bullet neighbors with different list attributes", () => {
    let withLists = addListNodes(basicSchema.spec.nodes, "paragraph block*", "block")
    let nodes = withLists.update("bullet_list", Object.assign({}, withLists.get("bullet_list"), {
      attrs: {tight: {default: false}},
      parseDOM: [{tag: "ul", getAttrs: () => ({tight: false})}],
      toDOM: () => ["ul", 0]
    }))
    let custom = new Schema({nodes, marks: basicSchema.spec.marks})
    let b = customBuilders(custom)
    let d = b.doc(
      b.ul({tight: true}, b.li(b.p("left"))),
      b.p("middle"),
      b.ul({tight: false}, b.li(b.p("right")))
    )
    let state = textState(d, textRange(d, "middle").start, textRange(d, "middle").end)
    let result = runCommand(state, "bullet_list", custom)
    assert.equal(result.ok, true)
    result.state.doc.check()
    // The tight list stays separate; the new default list merges with
    // the default-attribute list on the right.
    assert.equal(result.state.doc.childCount, 2)
    assert.equal(result.state.doc.child(0).attrs.tight, true)
    assert.equal(result.state.doc.child(1).attrs.tight, false)
    assert.equal(result.state.doc.child(1).childCount, 2)

    // With matching attributes everything merges into one list.
    let d2 = b.doc(
      b.ul({tight: false}, b.li(b.p("left"))),
      b.p("middle"),
      b.ul({tight: false}, b.li(b.p("right")))
    )
    let state2 = textState(d2, textRange(d2, "middle").start, textRange(d2, "middle").end)
    let result2 = runCommand(state2, "bullet_list", custom)
    assert.equal(result2.state.doc.childCount, 1)
    assert.equal(result2.state.doc.child(0).childCount, 3)
  })

  it("preserves sublists, follow-up paragraphs, inline images and marks in a reverse selection", () => {
    let d = doc(ul(li(p("first"), ul(li(p("sub")))),
                   li(p(em("keep"), " text ", img({src: "i.png"}))),
                   li(p("third"))))
    let imageBefore = nodePosition(d, "image")
    let imageNode = d.nodeAt(imageBefore)
    let markedBefore = textRange(d, "keep")
    let state = textState(d, markedBefore.start, textRange(d, "third").end, {reverse: true})
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, true)
    result.state.doc.check()

    let expected = doc(
      ul(li(p("first"), ul(li(p("sub"))))),
      ol(li(p(em("keep"), " text ", img({src: "i.png"}))), li(p("third")))
    )
    assert.ok(result.state.doc.eq(expected))

    // Reverse direction and text offsets survive.
    let sel = result.state.selection
    assert.ok(sel.anchor > sel.head)
    assert.equal(sel.head, textRange(result.state.doc, "keep").start)
    assert.equal(sel.anchor, textRange(result.state.doc, "third").end)

    // The inline image node moved with its item.
    assert.equal(result.state.doc.nodeAt(nodePosition(result.state.doc, "image")), imageNode)
  })

  it("moves an inline NodeSelection together with its node", () => {
    let d = doc(ul(li(p("a", img({src: "j.png"}), "b"))))
    let imagePos = nodePosition(d, "image")
    let imageNode = d.nodeAt(imagePos)
    let state = EditorState.create({doc: d, selection: new NodeSelection(d.resolve(imagePos))})
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, true)
    assert.ok(result.state.selection instanceof NodeSelection)
    assert.equal(result.state.selection.node, imageNode)
    result.state.doc.check()
  })

  it("answers queries consistently with execution without changing the document", () => {
    let d = doc(p("alpha"), hr(), p("beta"))
    let state = textState(d, 1, d.content.size - 1)
    let snapshot = d.toJSON()

    assert.equal(query(state, "bullet_list"), false)
    assert.deepEqual(state.doc.toJSON(), snapshot)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, false)
    assert.equal(result.transactions, 0)
    assert.deepEqual(result.state.doc.toJSON(), snapshot)

    let ok2 = query(state, "ordered_list")
    assert.equal(ok2, false)
  })

  it("is refused by a schema that disallows the list type, then converts an allowed type", () => {
    let nodes = addListNodes(basicSchema.spec.nodes, "paragraph block*", "block")
      .update("doc", Object.assign({}, basicSchema.spec.nodes.get("doc"),
                                   {content: "paragraph* ordered_list*"}))
    let custom = new Schema({nodes, marks: basicSchema.spec.marks})
    let b = customBuilders(custom)
    let d = b.doc(b.p("hello"))
    let state = textState(d, 2, 2)

    let refused = runCommand(state, "bullet_list", custom)
    assert.equal(refused.ok, false)
    assert.equal(refused.transactions, 0)
    assert.ok(refused.state.doc.eq(d))
    assert.equal(query(state, "bullet_list", custom), false)

    let allowed = runCommand(state, "ordered_list", custom)
    assert.equal(allowed.ok, true)
    assert.equal(allowed.transactions, 1)
    allowed.state.doc.check()
    assert.ok(allowed.state.doc.eq(b.doc(b.ol(b.li(b.p("hello"))))))
  })

  it("excludes the next item when the selection end lands exactly at its start", () => {
    let d = doc(ol({order: 7}, li(p("A")), li(p("B")), li(p("C")), li(p("D"))))
    let head = textRange(d, "C").start
    let state = textState(d, textRange(d, "B").start, head)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    let expected = doc(ol({order: 7}, li(p("A"))),
                       ul(li(p("B"))),
                       ol({order: 9}, li(p("C")), li(p("D"))))
    assert.ok(result.state.doc.eq(expected))
    // The anchor keeps its offset in B; the head stays at C's start.
    let sel = result.state.selection
    assert.equal(sel.anchor, textRange(result.state.doc, "B").start)
    assert.equal(sel.head, textRange(result.state.doc, "C").start)
    assert.equal(sel.anchor < sel.head, true)
  })

  it("excludes the next paragraph whose start coincides with the selection end", () => {
    let d = doc(p("alpha"), p("beta"))
    let state = textState(d, textRange(d, "alpha").start + 1, textRange(d, "beta").start)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    let expected = doc(ul(li(p("alpha"))), p("beta"))
    assert.ok(result.state.doc.eq(expected))
    let sel = result.state.selection
    assert.equal(sel.anchor, textRange(result.state.doc, "alpha").start + 1)
    assert.equal(sel.head, textRange(result.state.doc, "beta").start)
  })

  it("keeps an item whole when the head sits at a later inner paragraph's start", () => {
    let d = doc(ol(li(p("A")), li(p("B1"), p("B2")), li(p("C"))))
    let state = textState(d, textRange(d, "B1").start, textRange(d, "B2").start)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    // Item B (with both its paragraphs) is converted; C is untouched.
    assert.ok(result.state.doc.eq(doc(
      ol(li(p("A"))),
      ul(li(p("B1"), p("B2"))),
      ol({order: 3}, li(p("C")))
    )))
  })

  it("keeps a reverse selection pointing at the excluded block's start", () => {
    let d = doc(ol({order: 7}, li(p("A")), li(p("B")), li(p("C"))))
    let state = textState(d, textRange(d, "B").start + 1, textRange(d, "C").start, {reverse: true})
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.ok(result.state.doc.eq(doc(ol({order: 7}, li(p("A"))),
                                     ul(li(p("B"))),
                                     ol({order: 9}, li(p("C"))))))
    let sel = result.state.selection
    assert.ok(sel.anchor > sel.head)
    assert.equal(sel.anchor, textRange(result.state.doc, "C").start)
    assert.equal(sel.head, textRange(result.state.doc, "B").start + 1)
  })

  it("processes the whole paragraph around a collapsed cursor and keeps stored marks", () => {
    let d = doc(p("abc"))
    let state = EditorState.create({
      doc: d,
      selection: TextSelection.create(d, 2),
      storedMarks: [schema.marks.em.create()]
    })
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    assert.ok(result.state.doc.eq(doc(ul(li(p("abc"))))))
    assert.deepEqual(result.state.storedMarks.map(mark => mark.type.name), ["em"])
    assert.equal(result.state.selection.head, textRange(result.state.doc, "abc").start + 1)
  })

  it("processes the whole item around a collapsed cursor inside it", () => {
    let d = doc(ol(li(p("abc")), li(p("def"))))
    let state = textState(d, textRange(d, "abc").start + 1)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, true)
    result.state.doc.check()
    // The remaining ordered list fragment now starts at the number its
    // surviving item ("def") was displaying (2).
    assert.ok(result.state.doc.eq(doc(ul(li(p("abc"))), ol({order: 2}, li(p("def"))))))
  })

  it("does nothing when converting to the same list style, and stays idempotent", () => {
    let d = doc(ul(li(p("one")), li(p("two"))))
    let anchor = textRange(d, "one").start
    let head = textRange(d, "two").end
    let state = textState(d, anchor, head)

    assert.equal(query(state, "bullet_list"), false)
    let result = runCommand(state, "bullet_list")
    assert.equal(result.ok, false)
    assert.equal(result.transactions, 0)
    assert.ok(result.state.doc.eq(d))
    assert.equal(result.state.selection.anchor, anchor)
    assert.equal(result.state.selection.head, head)

    // After a real conversion, running the new style again is a no-op too.
    let converted = runCommand(state, "ordered_list").state
    assert.equal(query(converted, "ordered_list"), false)
    let again = runCommand(converted, "ordered_list")
    assert.equal(again.ok, false)
    assert.equal(again.transactions, 0)
    assert.ok(again.state.doc.eq(converted.doc))
    assert.equal(again.state.selection.anchor, converted.selection.anchor)
    assert.equal(again.state.selection.head, converted.selection.head)
  })

  it("rejects ranges that cross parent items through a nested list", () => {
    let d = doc(ul(li(p("x"), ul(li(p("deep")))), li(p("y"))))
    let state = textState(d, textRange(d, "deep").start, textRange(d, "y").end)
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, false)
    assert.equal(result.transactions, 0)
    assert.ok(result.state.doc.eq(d))
  })

  it("rejects a range mixing in a block that is neither a paragraph nor a list", () => {
    let d = doc(p("a"), hr(), p("b"))
    let state = textState(d, 1, d.content.size - 1)
    let result = runCommand(state, "ordered_list")
    assert.equal(result.ok, false)
    assert.equal(result.transactions, 0)
  })
})
