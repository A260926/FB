// Standalone Node tests for convertSelectedList.
//
// Run from the repository root after building the package:
//   npm run prepare
//   node --test test/convert-selected-list.test.mjs
//
// The tests exercise the built ESM output in ../dist with real
// EditorState instances and real transactions.

import {test} from "node:test"
import assert from "node:assert/strict"

import {EditorState, TextSelection, NodeSelection, Selection} from "prosemirror-state"
import {Schema} from "prosemirror-model"
import {
  schema, doc, p, li, ol, ul, img, h1, hr, blockquote, strong, builders
} from "prosemirror-test-builder"
import {schema as basicSchema} from "prosemirror-schema-basic"

import {
  convertSelectedList, addListNodes, bulletList,
  wrapInList, splitListItem, liftListItem, sinkListItem
} from "../dist/index.js"

const bullet = convertSelectedList(schema.nodes.bullet_list)
const ordered = convertSelectedList(schema.nodes.ordered_list)

/// Build a selection from the `<a>` / `<b>` tags embedded in a
/// prosemirror-test-builder document, mirroring the suite's own helper.
function selectionFor(d) {
  let a = d.tag.a, b = d.tag.b
  if (a == null) return Selection.atStart(d)
  let $a = d.resolve(a)
  if ($a.parent.inlineContent) return new TextSelection($a, b != null ? d.resolve(b) : $a)
  return new NodeSelection($a)
}

/// Create a real EditorState, run the command with a dispatcher that
/// applies every transaction, and report what happened.
function applyCommand(d, command, options = {}) {
  let state = EditorState.create({
    doc: d,
    selection: options.selection || selectionFor(d),
    storedMarks: options.storedMarks
  })
  let dispatches = []
  let ok = command(state, tr => {
    dispatches.push(tr)
    state = state.apply(tr)
  })
  return {ok, state, dispatches}
}

function queryOnly(d, command) {
  let state = EditorState.create({doc: d, selection: selectionFor(d)})
  let result = command(state)
  return {result, state}
}

function orderedNumbers(listNode) {
  return listNode.children.map((_, i) => listNode.attrs.order + i)
}

function findNodes(node, predicate) {
  let found = []
  node.descendants((child, pos) => {
    if (predicate(child, pos)) found.push({node: child, pos})
  })
  return found
}

test("query mode agrees with dispatch and sends nothing", () => {
  let d = doc(p("<a>one"), p("two<b>"))
  let q = queryOnly(d, bullet)
  assert.equal(q.result, true)
  assert.ok(q.state.doc.eq(d), "query must not change the document")

  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)
  assert.equal(r.dispatches.length, 1, "a successful run dispatches exactly one transaction")
  assert.ok(r.state.doc.eq(doc(ul(li(p("one")), li(p("two"))))))

  let bad = doc(p("a<a>"), h1("head"), p("b<b>"))
  let badQuery = queryOnly(bad, bullet)
  assert.equal(badQuery.result, false)
  assert.ok(badQuery.state.doc.eq(bad))

  let badRun = applyCommand(bad, bullet)
  assert.equal(badRun.ok, false)
  assert.equal(badRun.dispatches.length, 0)
  assert.ok(badRun.state.doc.eq(bad))
})

test("converts a selection spanning paragraphs and both list types into one bullet list", () => {
  let d = doc(
    p("<a>First paragraph"),
    ol({order: 3}, li(p("OL one")), li(p("OL two"))),
    ul(li(p("UL one")), li(p("UL two"))),
    p("Last paragraph<b>")
  )

  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)
  assert.equal(r.dispatches.length, 1)

  let expected = doc(ul(
    li(p("First paragraph")),
    li(p("OL one")), li(p("OL two")),
    li(p("UL one")), li(p("UL two")),
    li(p("Last paragraph"))
  ))
  assert.ok(r.state.doc.eq(expected), r.state.doc.toString())

  let list = r.state.doc.firstChild
  assert.equal(list.type.name, "bullet_list")
  assert.equal(list.childCount, 6)
})

test("converting the same mixed selection to ordered starts numbering at 1 (first unit is a paragraph)", () => {
  let d = doc(
    p("<a>First paragraph"),
    ol({order: 3}, li(p("OL one")), li(p("OL two"))),
    ul(li(p("UL one"))),
    p("Last paragraph<b>")
  )

  let r = applyCommand(d, ordered)
  assert.equal(r.ok, true)
  let list = r.state.doc.firstChild
  assert.equal(list.type.name, "ordered_list")
  assert.equal(list.attrs.order, 1)
  assert.deepEqual(orderedNumbers(list), [1, 2, 3, 4, 5])
})

test("converting only middle items of an ordered list preserves side types, attributes and numbers", () => {
  // A, B, C, D are displayed as 7, 8, 9, 10 in one list starting at 7.
  let d = doc(ol({order: 7},
    li(p("A")), li(p("B<a>")), li(p("C<b>")), li(p("D"))))

  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)
  assert.equal(r.dispatches.length, 1)

  let [left, middle, right] = r.state.doc.children
  assert.equal(left.type.name, "ordered_list")
  assert.equal(left.attrs.order, 7)
  assert.equal(left.childCount, 1)
  assert.equal(left.child(0).textContent, "A")

  assert.equal(middle.type.name, "bullet_list")
  assert.equal(middle.childCount, 2)
  assert.deepEqual(middle.children.map(i => i.textContent), ["B", "C"])

  assert.equal(right.type.name, "ordered_list")
  assert.equal(right.attrs.order, 10, "the surviving D must still be displayed as 10")
  assert.equal(right.childCount, 1)
  assert.equal(right.child(0).textContent, "D")

  assert.ok(r.state.doc.eq(doc(
    ol({order: 7}, li(p("A"))),
    ul(li(p("B")), li(p("C"))),
    ol({order: 10}, li(p("D")))
  )))

  // The mapped selection keeps the same text offsets inside B and C.
  let sel = r.state.selection
  assert.ok(sel instanceof TextSelection)
  assert.equal(r.state.doc.resolve(sel.anchor).parent.textContent, "B")
  assert.equal(r.state.doc.resolve(sel.anchor).parentOffset, 1)
  assert.equal(r.state.doc.resolve(sel.head).parent.textContent, "C")
  assert.equal(r.state.doc.resolve(sel.head).parentOffset, 1)
})

test("a trailing end exactly at the start of the next item excludes that item", () => {
  let d = doc(ol({order: 7},
    li(p("A")), li(p("B<a>")), li(p("C")), li(p("<b>D"))))

  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)

  let [left, middle, right] = r.state.doc.children
  assert.equal(left.attrs.order, 7)
  assert.equal(middle.type.name, "bullet_list")
  assert.deepEqual(middle.children.map(i => i.textContent), ["B", "C"])
  assert.equal(right.type.name, "ordered_list")
  assert.equal(right.attrs.order, 10)
  assert.equal(right.child(0).textContent, "D")

  // The original head sat at offset 0 of D's paragraph and follows it.
  let head = r.state.doc.resolve(r.state.selection.head)
  assert.equal(head.parent.textContent, "D")
  assert.equal(head.parentOffset, 0)
})

test("a trailing end exactly at the start of the next paragraph excludes that paragraph", () => {
  let d = doc(p("One<a>"), p("<b>Two"), p("Three"))
  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)
  assert.ok(r.state.doc.eq(doc(ul(li(p("One"))), p("Two"), p("Three"))))

  let head = r.state.doc.resolve(r.state.selection.head)
  assert.equal(head.parent.textContent, "Two")
  assert.equal(head.parentOffset, 0)
  let anchor = r.state.doc.resolve(r.state.selection.anchor)
  assert.equal(anchor.parent.textContent, "One")
  assert.equal(anchor.parentOffset, 3)
})

test("merges with mergeable same-type neighbors on both sides", () => {
  let d = doc(
    ul(li(p("left"))),
    p("mid<a>1"), p("mid<b>2"),
    ul(li(p("right")))
  )
  let r = applyCommand(d, bullet)
  assert.equal(r.ok, true)
  assert.equal(r.state.doc.childCount, 1, "all adjacent bullet lists merge")
  let list = r.state.doc.firstChild
  assert.equal(list.type.name, "bullet_list")
  assert.deepEqual(list.children.map(i => i.textContent),
    ["left", "mid1", "mid2", "right"])
  assert.ok(r.state.doc.eq(doc(ul(
    li(p("left")), li(p("mid1")), li(p("mid2")), li(p("right"))
  ))))
})

test("does not merge ordered neighbors whose numbering does not connect", () => {
  let d = doc(
    ol({order: 1}, li(p("A"))),
    p("B<a>"), p("C<b>"),
    ol({order: 9}, li(p("D")))
  )
  let r = applyCommand(d, ordered)
  assert.equal(r.ok, true)
  assert.equal(r.state.doc.childCount, 3)
  assert.deepEqual(r.state.doc.children.map(l => [l.type.name, l.attrs.order]),
    [["ordered_list", 1], ["ordered_list", 1], ["ordered_list", 9]])
})

test("does not merge bullet neighbors whose attributes differ", () => {
  let basicNodes = basicSchema.spec.nodes
  let nodes = addListNodes(basicNodes, "paragraph block*", "block").toObject()
  nodes.bullet_list = {
    ...bulletList,
    attrs: {tone: {default: "plain"}},
    content: "list_item+",
    group: "block"
  }
  let customSchema = new Schema({nodes, marks: basicSchema.spec.marks})
  let b = builders(customSchema, {
    p: {nodeType: "paragraph"},
    li: {nodeType: "list_item"},
    ul: {nodeType: "bullet_list"}
  })

  let d = b.doc(
    b.ul({tone: "plain"}, b.li(b.p("left"))),
    b.p("mid<a>1"), b.p("mid<b>2"),
    b.ul({tone: "fancy"}, b.li(b.p("right")))
  )
  let state = EditorState.create({doc: d, selection: selectionFor(d)})
  let dispatches = []
  let ok = convertSelectedList(customSchema.nodes.bullet_list)(state, tr => {
    dispatches.push(tr)
    state = state.apply(tr)
  })
  assert.equal(ok, true)
  assert.equal(dispatches.length, 1)

  assert.equal(state.doc.childCount, 2)
  let [merged, fancy] = state.doc.children
  assert.equal(merged.type.name, "bullet_list")
  assert.equal(merged.attrs.tone, "plain", "the default target takes the plain attribute")
  assert.deepEqual(merged.children.map(i => i.textContent), ["left", "mid1", "mid2"])
  assert.equal(fancy.attrs.tone, "fancy", "the differently attributed neighbor stays separate")
  assert.deepEqual(fancy.children.map(i => i.textContent), ["right"])
})

test("reverse selection with sublists and inline nodes keeps direction, offsets and subtrees", () => {
  // Tag <a> is in the later gamma paragraph (anchor), <b> in the
  // earlier alpha paragraph (head): the selection is reversed.
  let d = doc(ul(
    li(p("al<b>pha", img(), strong("bold"), "x"),
      ul(li(p("nested one")), li(p("nested two")))),
    li(p("beta")),
    li(p("gam<a>ma"))
  ))

  let r = applyCommand(d, ordered)
  assert.equal(r.ok, true)
  assert.equal(r.dispatches.length, 1)

  let sel = r.state.selection
  assert.ok(sel instanceof TextSelection)
  assert.ok(sel.anchor > sel.head, "reverse direction (anchor after head) is preserved")

  let anchor = r.state.doc.resolve(sel.anchor)
  assert.equal(anchor.parent.textContent, "gamma")
  assert.equal(anchor.parentOffset, 3, "anchor stays at the same offset inside 'gamma'")
  let head = r.state.doc.resolve(sel.head)
  assert.equal(head.parent.textContent, "alphaboldx")
  assert.equal(head.parentOffset, 2, "head stays at the same offset inside 'alpha'")

  let list = r.state.doc.firstChild
  assert.equal(list.type.name, "ordered_list")
  assert.equal(list.attrs.order, 1)
  assert.equal(list.childCount, 3)

  let alphaItem = list.child(0)
  // The nested sublist survives inside the original item.
  let nested = alphaItem.children.find(c => c.type.name === "bullet_list")
  assert.ok(nested, "nested sublist is preserved with its item")
  assert.equal(nested.childCount, 2)
  assert.deepEqual(nested.children.map(i => i.textContent), ["nested one", "nested two"])

  // Inline image and text marks survive.
  let images = findNodes(alphaItem, n => n.type.name === "image")
  assert.equal(images.length, 1)
  let bold = findNodes(alphaItem, n => n.isText && n.marks.some(m => m.type.name === "strong"))
  assert.ok(bold.some(({node}) => node.text === "bold"), "strong mark is preserved")

  // The other top-level items are untouched apart from the wrapper type.
  assert.equal(list.child(1).textContent, "beta")
  assert.equal(list.child(2).textContent, "gamma")
})

test("later paragraphs and nested lists inside a converted item are kept with it", () => {
  // The collapsed cursor is in the item's first paragraph, but the item
  // also has a later paragraph and a sublist; that whole item moves as
  // one unit, while the unselected sibling stays in its original list.
  let d = doc(ul(
    li(p("first<a>"), p("second paragraph"), ul(li(p("deep")))),
    li(p("other"))
  ))
  let r = applyCommand(d, ordered)
  assert.equal(r.ok, true)
  assert.equal(r.state.doc.childCount, 2)

  let [converted, siblingList] = r.state.doc.children
  assert.equal(converted.type.name, "ordered_list")
  assert.equal(converted.childCount, 1)
  assert.equal(siblingList.type.name, "bullet_list")
  assert.equal(siblingList.childCount, 1)
  assert.equal(siblingList.child(0).textContent, "other")

  let item = converted.child(0)
  assert.equal(item.childCount, 3, "the item keeps its two paragraphs and its sublist")
  assert.equal(item.child(0).textContent, "first")
  assert.equal(item.child(1).textContent, "second paragraph")
  let nested = item.child(2)
  assert.equal(nested.type.name, "bullet_list")
  assert.equal(nested.child(0).textContent, "deep")

  // The collapsed cursor stays at the same offset in the first paragraph.
  let $sel = r.state.doc.resolve(r.state.selection.anchor)
  assert.equal($sel.parent.textContent, "first")
  assert.equal($sel.parentOffset, 5)
})

test("a NodeSelection on an inline node follows that node", () => {
  let d = doc(ul(li(p("before", img(), "after")), li(p("other"))))
  let imageNode = null
  let imagePos = null
  d.descendants((node, pos) => {
    if (node.type.name === "image") { imageNode = node; imagePos = pos }
  })
  assert.ok(imageNode)

  let state = EditorState.create({doc: d, selection: NodeSelection.create(d, imagePos)})
  let dispatches = []
  let ok = ordered(state, tr => {
    dispatches.push(tr)
    state = state.apply(tr)
  })
  assert.equal(ok, true)
  assert.equal(dispatches.length, 1)
  assert.ok(state.selection instanceof NodeSelection)
  assert.equal(state.selection.node, imageNode, "the NodeSelection follows the same image node")

  assert.ok(state.doc.eq(doc(
    ol(li(p("before", img(), "after"))),
    ul(li(p("other")))
  )))
})

test("a collapsed cursor converts the paragraph or item it is in and keeps storedMarks", () => {
  let d = doc(ul(li(p("hel<a>lo"))))
  let state = EditorState.create({
    doc: d,
    selection: TextSelection.create(d, d.tag.a),
    storedMarks: [schema.marks.strong.create()]
  })
  let dispatches = []
  let ok = ordered(state, tr => {
    dispatches.push(tr)
    state = state.apply(tr)
  })
  assert.equal(ok, true)
  assert.equal(dispatches.length, 1)

  assert.ok(state.selection instanceof TextSelection && state.selection.empty)
  let $sel = state.doc.resolve(state.selection.anchor)
  assert.equal($sel.parent.textContent, "hello")
  assert.equal($sel.parentOffset, 3)

  assert.ok(state.storedMarks && state.storedMarks.length === 1)
  assert.equal(state.storedMarks[0].type.name, "strong", "collapsed cursor storedMarks are retained")
  assert.ok(state.doc.eq(doc(ol(li(p("hello"))))))
})

test("rejects mixed non-paragraph/list same-level blocks without a transaction", () => {
  let cases = [
    doc(p("a<a>"), h1("HEAD"), p("b<b>")),
    doc(p("a<a>"), hr(), p("b<b>"))
  ]
  for (let d of cases) {
    let r = applyCommand(d, bullet)
    assert.equal(r.ok, false)
    assert.equal(r.dispatches.length, 0)
    assert.ok(r.state.doc.eq(d))
  }
})

test("rejects selections crossing containers or parent items", () => {
  // One endpoint in a blockquote, one in a top-level paragraph.
  let crossContainer = doc(blockquote(p("a<a>")), p("b<b>"))
  let r1 = applyCommand(crossContainer, bullet)
  assert.equal(r1.ok, false)
  assert.equal(r1.dispatches.length, 0)
  assert.ok(r1.state.doc.eq(crossContainer))

  // From an outer item's own paragraph into a nested sublist item.
  let crossParent = doc(ul(li(p("outer<a>"),
    ul(li(p("n1")), li(p("n2<b>"))))))
  let r2 = applyCommand(crossParent, bullet)
  assert.equal(r2.ok, false)
  assert.equal(r2.dispatches.length, 0)
  assert.ok(r2.state.doc.eq(crossParent))

  // From a nested item to a sibling top-level item.
  let crossLayers = doc(ul(
    li(p("outer"), ul(li(p("nested<a>")))),
    li(p("sibling<b>"))
  ))
  let r3 = applyCommand(crossLayers, bullet)
  assert.equal(r3.ok, false)
  assert.equal(r3.dispatches.length, 0)
  assert.ok(r3.state.doc.eq(crossLayers))
})

test("a schema-disallowed combination rejects atomically and later valid conversion still works", () => {
  // Items may only contain headings in this schema, so wrapping plain
  // paragraphs into list items is impossible.
  let restrictiveNodes = addListNodes(basicSchema.spec.nodes, "heading+", "block").toObject()
  let restrictiveSchema = new Schema({nodes: restrictiveNodes, marks: basicSchema.spec.marks})
  let rb = builders(restrictiveSchema, {
    p: {nodeType: "paragraph"},
    li: {nodeType: "list_item"},
    ul: {nodeType: "bullet_list"},
    h1: {nodeType: "heading", level: 1}
  })

  let bad = rb.doc(rb.ul(rb.li(rb.h1("item"))), rb.p("loose<a>"), rb.p("para<b>"))
  let badState = EditorState.create({doc: bad, selection: selectionFor(bad)})
  let badDispatches = []
  let badOk = convertSelectedList(restrictiveSchema.nodes.bullet_list)(badState, tr => {
    badDispatches.push(tr)
    badState = badState.apply(tr)
  })
  assert.equal(badOk, false)
  assert.equal(badDispatches.length, 0)
  assert.ok(badState.doc.eq(bad), "rejected conversion leaves the document untouched")

  // The standard schema still converts normally afterwards.
  let good = doc(p("x<a>y"), p("z<b>"))
  let recovery = applyCommand(good, bullet)
  assert.equal(recovery.ok, true)
  assert.equal(recovery.dispatches.length, 1)
  assert.ok(recovery.state.doc.eq(doc(ul(li(p("xy")), li(p("z"))))))
})

test("re-applying the same style to the resulting selection is a no-op", () => {
  let d = doc(ol({order: 7},
    li(p("A")), li(p("B<a>")), li(p("C<b>")), li(p("D"))))

  let first = applyCommand(d, bullet)
  assert.equal(first.ok, true)
  let state1 = first.state
  let anchor1 = state1.selection.anchor
  let head1 = state1.selection.head
  assert.ok(state1.doc.eq(doc(
    ol({order: 7}, li(p("A"))),
    ul(li(p("B")), li(p("C"))),
    ol({order: 10}, li(p("D")))
  )))

  let dispatches = []
  let secondOk = bullet(state1, tr => {
    dispatches.push(tr)
    state1 = state1.apply(tr)
  })
  assert.equal(secondOk, false)
  assert.equal(dispatches.length, 0, "an identical result sends no transaction")
  assert.equal(state1.selection.anchor, anchor1, "selection anchor is unchanged")
  assert.equal(state1.selection.head, head1, "selection head is unchanged")
  assert.ok(state1.doc.eq(first.state.doc), "document is unchanged")
})

test("partial text selection inside one paragraph or item processes the whole unit", () => {
  // Only a word inside one plain paragraph is selected.
  let paraDoc = doc(p("foo<a>barbaz<b>qux"))
  let paraRun = applyCommand(paraDoc, bullet)
  assert.equal(paraRun.ok, true)
  assert.ok(paraRun.state.doc.eq(doc(ul(li(p("foobarbazqux"))))))
  let sel = paraRun.state.selection
  assert.ok(sel instanceof TextSelection && !sel.empty)
  assert.equal(paraRun.state.doc.resolve(sel.anchor).parentOffset, 3)
  assert.equal(paraRun.state.doc.resolve(sel.head).parentOffset, 9)

  // Any text inside one list item converts that whole item.
  let itemDoc = doc(ul(li(p("foo<a>bar<b>baz")), li(p("sibling"))))
  let itemRun = applyCommand(itemDoc, ordered)
  assert.equal(itemRun.ok, true)
  assert.ok(itemRun.state.doc.eq(doc(
    ol(li(p("foobarbaz"))),
    ul(li(p("sibling")))
  )))
  let itemSel = itemRun.state.selection
  assert.equal(itemRun.state.doc.resolve(itemSel.anchor).parentOffset, 3)
  assert.equal(itemRun.state.doc.resolve(itemSel.head).parentOffset, 6)
})

test("existing wrap/split/lift/sink commands keep working against the built module", () => {
  let wrapped = applyCommand(doc(p("<a>foo")), wrapInList(schema.nodes.bullet_list))
  assert.equal(wrapped.ok, true)
  assert.ok(wrapped.state.doc.eq(doc(ul(li(p("foo"))))))

  let split = applyCommand(doc(ul(li(p("foo<a>bar")))), splitListItem(schema.nodes.list_item))
  assert.equal(split.ok, true)
  assert.ok(split.state.doc.eq(doc(ul(li(p("foo")), li(p("bar"))))))

  let lift = applyCommand(doc(p("a"), ul(li(p("b<a>"))), p("c")), liftListItem(schema.nodes.list_item))
  assert.equal(lift.ok, true)
  assert.ok(lift.state.doc.eq(doc(p("a"), p("b"), p("c"))))

  let sink = applyCommand(
    doc(ul(li(p("one")), li(p("t<a><b>wo")), li(p("three")))),
    sinkListItem(schema.nodes.list_item)
  )
  assert.equal(sink.ok, true)
  assert.ok(sink.state.doc.eq(doc(
    ul(li(p("one"), ul(li(p("two")))), li(p("three")))
  )))
})
