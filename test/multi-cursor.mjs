// Multi-cursor selection suite for the extended prosemirror-state build.
// Run through `node task_support/run.mjs target` (or directly with
// `node task_support/execute.mjs`). The `check` argument is the
// assertion interface from task_support/checks.mjs.
import {createRequire} from 'node:module'

const require = createRequire(import.meta.url)
const {Schema, Slice, Fragment} = require('prosemirror-model')
const {
  EditorState,
  MultiTextSelection,
  TextSelection,
  NodeSelection,
  AllSelection,
  Selection,
  Plugin,
  PluginKey
} = require('../dist/index.js')

const schema = new Schema({
  nodes: {
    doc: {content: 'paragraph+'},
    paragraph: {content: 'text*'},
    text: {}
  },
  marks: {
    strong: {},
    em: {},
    code: {},
    color: {attrs: {value: {default: 'red'}}}
  }
})

const marks = schema.marks
const strongMark = () => marks.strong.create()
const emMark = () => marks.em.create()
const codeMark = () => marks.code.create()
const colorMark = (value = 'blue') => marks.color.create({value})

function markByName(name) {
  if (name.startsWith('color:')) return colorMark(name.slice('color:'.length))
  return marks[name].create()
}

function markLabel(mark) {
  return mark.type.name + (mark.type.name === 'color' ? ':' + mark.attrs.value : '')
}

function docFromSegments(segments) {
  let paragraph = schema.node('paragraph', null, segments.map(([text, markNames]) =>
    schema.text(text, (markNames || []).map(markByName))))
  return schema.node('doc', null, [paragraph])
}

function plainDoc(text) {
  return docFromSegments([[text, []]])
}

// Flatten the document into {text, marks:[labels]} chunks.
function textSegments(doc) {
  let out = []
  doc.descendants((node) => {
    if (node.isText) out.push({text: node.text, marks: node.marks.map(markLabel)})
  })
  return out
}

function labelsOfCursorMarks(cursorMarks) {
  return cursorMarks ? cursorMarks.map((slot) => (slot === null ? null : slot.map(markLabel))) : null
}

function labelsOfState(state) {
  return labelsOfCursorMarks(state.cursorMarks)
}

// A command with the standard ProseMirror command signature
// (state, dispatch) => boolean, built on the real transaction mark
// entry points.
const addMarkCommand = (mark) => (state, dispatch) => {
  dispatch(state.tr.addStoredMark(mark))
  return true
}
const removeMarkCommand = (mark) => (state, dispatch) => {
  dispatch(state.tr.removeStoredMark(mark))
  return true
}
const setMarksCommand = (markSet) => (state, dispatch) => {
  dispatch(state.tr.setStoredMarks(markSet))
  return true
}

function invokeCommand(state, command) {
  let next = state
  let result = command(state, (tr) => { next = state.apply(tr) })
  return {result, state: next}
}

function multiState(doc, positions, primary = 0, cursorMarks) {
  let config = {doc, selection: MultiTextSelection.create(doc, positions, primary)}
  if (cursorMarks !== undefined) config.cursorMarks = cursorMarks
  return EditorState.create(config)
}

export const cases = [
  // ---------------------------------------------------------------- geometry
  {
    group: 'geometry',
    name: 'create sorts positions, reorders primary and exposes empty aligned ranges',
    run(check) {
      let doc = plainDoc('abcdefghij')

      // Passed array order is arbitrary; primary is an index into it.
      let sel = MultiTextSelection.create(doc, [9, 2, 6], 2)
      check.deepEqual(sel.positions, [2, 6, 9])
      check.equal(sel.primary, 1) // passed index 2 -> position 6 -> sorted index 1
      check.equal(sel.anchor, 6)
      check.equal(sel.head, 6)
      check.equal(sel.ranges.length, 3)
      check.deepEqual(sel.ranges.map((r) => r.$from.pos), [2, 6, 9])
      check.deepEqual(sel.ranges.map((r) => r.$to.pos), [2, 6, 9])
      check.ok(sel.ranges.every((r) => r.$from === r.$to))
      check.ok(sel.empty)

      // Default primary is the first entry of the passed array.
      let first = MultiTextSelection.create(doc, [5, 2])
      check.deepEqual(first.positions, [2, 5])
      check.equal(first.primary, 1) // passed[0] = 5 is the second sorted slot
      check.equal(first.anchor, 5)
      check.equal(first.head, 5)

      // The primary cursor is the anchor/head even when it is not the
      // lowest sorted position.
      let primaryFirst = MultiTextSelection.create(doc, [2, 9, 6], 1) // primary -> 9
      check.deepEqual(primaryFirst.positions, [2, 6, 9])
      check.equal(primaryFirst.primary, 2)
      check.equal(primaryFirst.anchor, 9)
    }
  },

  {
    group: 'geometry',
    name: 'create rejects invalid positions and primary indexes with RangeError',
    run(check) {
      let doc = plainDoc('abcd')
      let invalid = [
        () => MultiTextSelection.create(doc, []),
        () => MultiTextSelection.create(doc, null),
        () => MultiTextSelection.create(doc, 'nope'),
        () => MultiTextSelection.create(doc, [2, 2]),
        () => MultiTextSelection.create(doc, [2.5]),
        () => MultiTextSelection.create(doc, [Number.NaN]),
        () => MultiTextSelection.create(doc, [-1]),
        () => MultiTextSelection.create(doc, [doc.content.size]), // root / after document
        () => MultiTextSelection.create(doc, [0]), // document root, not inline content
        () => MultiTextSelection.create(doc, [2], -1),
        () => MultiTextSelection.create(doc, [2], 1),
        () => MultiTextSelection.create(doc, [2], 1.5),
        () => MultiTextSelection.create(doc, [2], '0')
      ]
      for (let fn of invalid) check.throws(fn, RangeError)
      check.doesNotThrow(() => MultiTextSelection.create(doc, [1, 5], 0)) // paragraph edges
      check.throws(() => MultiTextSelection.fromJSON(doc, {type: 'multiText'}), RangeError)
      check.throws(() => MultiTextSelection.fromJSON(doc, {type: 'multiText', positions: [0]}), RangeError)
    }
  },

  {
    group: 'geometry',
    name: 'eq, multiText JSON registration and bookmark round trip',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let sel = MultiTextSelection.create(doc, [3, 8], 1)
      let same = MultiTextSelection.create(doc, [3, 8], 1)
      let otherPrimary = MultiTextSelection.create(doc, [3, 8], 0)
      let otherPositions = MultiTextSelection.create(doc, [3, 9], 1)

      check.ok(sel.eq(same))
      check.ok(!sel.eq(otherPrimary))
      check.ok(!sel.eq(otherPositions))
      check.ok(!sel.eq(TextSelection.create(doc, 3)))

      check.deepEqual(sel.toJSON(), {type: 'multiText', positions: [3, 8], primary: 1})
      let restored = Selection.fromJSON(doc, sel.toJSON())
      check.ok(restored instanceof MultiTextSelection)
      check.ok(restored.eq(sel))
      let unsortedJson = Selection.fromJSON(doc, {type: 'multiText', positions: [8, 3], primary: 0})
      check.deepEqual(unsortedJson.positions, [3, 8])
      check.equal(unsortedJson.primary, 1) // primary named passed index 0 -> position 8 -> sorted index 1
      check.equal(unsortedJson.anchor, 8)

      let bookmark = sel.getBookmark()
      check.equal(typeof bookmark.map, 'function')
      check.equal(typeof bookmark.resolve, 'function')
      let resolved = bookmark.resolve(doc)
      check.ok(resolved instanceof MultiTextSelection)
      check.ok(resolved.eq(sel))
    }
  },

  {
    group: 'geometry',
    name: 'document steps map every cursor with association +1',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [2, 5, 9])

      // Coordinate insertion before every cursor shifts all of them by +1.
      let tr = state.tr.insertText('Z', 1)
      let next = state.apply(tr)
      check.ok(next.selection instanceof MultiTextSelection)
      check.deepEqual(next.selection.positions, [3, 6, 10])
      check.equal(next.selection.primary, 0)
      check.deepEqual(labelsOfState(next), [null, null, null])

      // The old state and its selection are untouched.
      check.deepEqual(state.selection.positions, [2, 5, 9])
      check.equal(state.doc.textContent, 'abcdefghij')

      // Mapping a cursor through an insertion at the cursor itself lands
      // after the inserted content (association direction +1).
      let atCursor = multiState(doc, [4])
      let moved = atCursor.apply(atCursor.tr.insertText('Q', 4))
      check.deepEqual(moved.selection.positions, [5])
    }
  },

  {
    group: 'geometry',
    name: 'merged cursors keep the lowest surviving origin and cursorMarks follows it',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [3, 5, 9], 2, [
        [strongMark()], [emMark()], [colorMark('blue')]
      ])

      // Deleting [3,5] (characters c,d) maps positions 3 and 5 onto the
      // same spot; the primary cursor (origin 2, position 9) is outside
      // that merge group.
      let merged = state.apply(state.tr.deleteRange(3, 5))
      check.deepEqual(merged.selection.positions, [3, 7])
      check.equal(merged.selection.primary, 1) // origin 2 now at sorted index 1
      check.deepEqual(labelsOfState(merged), [['strong'], ['color:blue']])
      check.deepEqual(merged.storedMarks.map(markLabel), ['color:blue']) // primary projection

      // Input after the merge uses the surviving slots' own formats.
      let typed = merged.apply(merged.tr.insertText('X'))
      check.deepEqual(typed.selection.positions, [4, 9])
      check.equal(typed.selection.primary, 1)
      check.deepEqual(labelsOfState(typed), [['strong'], ['color:blue']])
      check.deepEqual(textSegments(typed.doc), [
        {text: 'ab', marks: []},
        {text: 'X', marks: ['strong']},
        {text: 'efgh', marks: []},
        {text: 'X', marks: ['color:blue']},
        {text: 'ij', marks: []}
      ])

      // The pre-merge state still owns its original slots and document.
      check.deepEqual(state.selection.positions, [3, 5, 9])
      check.deepEqual(labelsOfState(state), [['strong'], ['em'], ['color:blue']])
    }
  },

  {
    group: 'geometry',
    name: 'a merge group containing the original primary keeps that primary slot',
    run(check) {
      let doc = plainDoc('abcdefghij')

      // Primary is origin 1 (position 5, em), inside the [3,5] merge group.
      let state = multiState(doc, [3, 5, 9], 1, [
        [strongMark()], [emMark()], [colorMark('blue')]
      ])
      let merged = state.apply(state.tr.deleteRange(3, 5))
      check.deepEqual(merged.selection.positions, [3, 7])
      check.equal(merged.selection.primary, 0) // surviving primary origin sorts first
      check.deepEqual(labelsOfState(merged), [['em'], ['color:blue']])
      check.deepEqual(merged.storedMarks.map(markLabel), ['em'])

      // Primary at the first merged origin survives with its own marks too.
      let other = multiState(doc, [3, 5, 9], 0, [
        [strongMark()], [emMark()], [codeMark()]
      ])
      let mergedOther = other.apply(other.tr.deleteRange(3, 5))
      check.equal(mergedOther.selection.primary, 0)
      check.deepEqual(labelsOfState(mergedOther), [['strong'], ['code']])
    }
  },

  {
    group: 'geometry',
    name: 'one cursor stays MultiTextSelection; no text landing falls back to plain Selection',
    run(check) {
      let doc = plainDoc('abcd')
      let state = multiState(doc, [2])
      check.ok(state.selection instanceof MultiTextSelection)
      let typed = state.apply(state.tr.insertText('Z'))
      check.ok(typed.selection instanceof MultiTextSelection)
      check.deepEqual(typed.selection.positions, [3])

      // A schema whose only remaining nodes are atom blocks has no text
      // landing for the mapped primary cursor.
      let blockSchema = new Schema({
        nodes: {
          doc: {content: 'paragraph* rule*'},
          paragraph: {content: 'text*'},
          rule: {atom: true, selectable: true},
          text: {}
        },
        marks: {}
      })
      let blockDoc = blockSchema.node('doc', null, [
        blockSchema.node('paragraph', null, [blockSchema.text('abc')]),
        blockSchema.nodes.rule.create()
      ])
      let blockState = EditorState.create({
        doc: blockDoc,
        selection: MultiTextSelection.create(blockDoc, [2])
      })
      let fallback = blockState.apply(blockState.tr.delete(0, 5))
      check.ok(!(fallback.selection instanceof MultiTextSelection))
      check.ok(fallback.selection instanceof NodeSelection ||
        fallback.selection instanceof AllSelection ||
        fallback.selection instanceof TextSelection)
      check.equal(fallback.cursorMarks, null)
      check.equal(fallback.doc.textContent, '')
    }
  },

  // -------------------------------------------------------------- formatting
  {
    group: 'formatting',
    name: 'setCursorMarks gives each cursor its own format and broadcast input never overwrites',
    run(check) {
      let doc = docFromSegments([
        ['ab', ['strong']],
        ['cd', ['em']],
        ['ef', []]
      ])
      let state = multiState(doc, [2, 4, 6])
      let formatted = state.apply(state.tr.setCursorMarks([null, [], [colorMark('blue')]]))

      check.deepEqual(labelsOfState(formatted), [null, [], ['color:blue']])
      check.equal(formatted.storedMarks, null) // primary slot is inherit (null)

      let typed = formatted.apply(formatted.tr.insertText('M'))
      check.deepEqual(typed.selection.positions, [3, 6, 9])
      check.equal(typed.selection.primary, 0)
      // Explicit slot correspondence survives the input transaction.
      check.deepEqual(labelsOfState(typed), [null, [], ['color:blue']])

      // Slot 0 inherited strong and merged into the strong run; slot 1
      // explicitly used no marks inside the em run; slot 2 used blue.
      check.deepEqual(textSegments(typed.doc), [
        {text: 'aMb', marks: ['strong']},
        {text: 'c', marks: ['em']},
        {text: 'M', marks: []},
        {text: 'd', marks: ['em']},
        {text: 'e', marks: []},
        {text: 'M', marks: ['color:blue']},
        {text: 'f', marks: []}
      ])
    }
  },

  {
    group: 'formatting',
    name: 'two consecutive inputs keep each cursor explicit format on the next transaction',
    run(check) {
      let doc = plainDoc('abcd')
      let state = multiState(doc, [2, 4], 0, [[strongMark()], [emMark()]])

      let first = state.apply(state.tr.insertText('X'))
      check.deepEqual(first.selection.positions, [3, 6])
      check.equal(first.selection.primary, 0)
      check.deepEqual(labelsOfState(first), [['strong'], ['em']])
      check.deepEqual(textSegments(first.doc), [
        {text: 'a', marks: []},
        {text: 'X', marks: ['strong']},
        {text: 'bc', marks: []},
        {text: 'X', marks: ['em']},
        {text: 'd', marks: []}
      ])

      // The explicit per-cursor formats are still pending for the second
      // transaction, so Y inherits the same slot formats and merges with X.
      let second = first.apply(first.tr.insertText('Y'))
      check.equal(second.doc.textContent, 'aXYbcXYd')
      check.deepEqual(second.selection.positions, [4, 8])
      check.equal(second.selection.primary, 0)
      check.deepEqual(labelsOfState(second), [['strong'], ['em']])
      check.deepEqual(textSegments(second.doc), [
        {text: 'a', marks: []},
        {text: 'XY', marks: ['strong']},
        {text: 'bc', marks: []},
        {text: 'XY', marks: ['em']},
        {text: 'd', marks: []}
      ])
    }
  },

  {
    group: 'formatting',
    name: 'format commands broadcast with setStoredMarks and add/remove edit each slot independently',
    run(check) {
      let doc = docFromSegments([['abcd', ['strong']], ['efgh', ['em']]])
      let state = multiState(doc, [2, 7])

      // addStoredMark bases each slot on its own explicit or inherited set:
      // cursor 0 inherits strong; cursor 1 inherits em.
      let added = invokeCommand(state, addMarkCommand(strongMark()))
      check.ok(added.result)
      state = added.state
      check.deepEqual(labelsOfState(state).map((slot) => slot.slice().sort()), [
        ['strong'], ['em', 'strong']
      ])
      check.deepEqual(state.storedMarks.map(markLabel), ['strong']) // primary projection

      // removeStoredMark removes em from every slot's own set without
      // touching the strong format of the first slot.
      let removed = invokeCommand(state, removeMarkCommand(emMark()))
      check.ok(removed.result)
      state = removed.state
      check.deepEqual(labelsOfState(state), [['strong'], ['strong']])

      // setStoredMarks / ensureMarks assign one shared format to all slots.
      let setAll = invokeCommand(state, setMarksCommand([codeMark()]))
      check.ok(setAll.result)
      state = setAll.state
      check.deepEqual(labelsOfState(state), [['code'], ['code']])

      state = state.apply(state.tr.ensureMarks([emMark()]))
      check.deepEqual(labelsOfState(state), [['em'], ['em']])
      check.deepEqual(state.storedMarks.map(markLabel), ['em'])

      // Inserting through the entry point uses the current broadcast
      // format (em) at every cursor while the surrounding document marks
      // remain intact; the W inside the em run merges with it.
      let typed = state.apply(state.tr.insertText('W'))
      check.deepEqual(typed.selection.positions, [3, 9])
      check.deepEqual(textSegments(typed.doc), [
        {text: 'a', marks: ['strong']},
        {text: 'W', marks: ['em']},
        {text: 'bcd', marks: ['strong']},
        {text: 'efWgh', marks: ['em']}
      ])
    }
  },

  {
    group: 'formatting',
    name: 'replaceSelection broadcasts closed inline slices and rejects open or block content early',
    run(check) {
      let doc = plainDoc('abcd')
      let state = multiState(doc, [2, 4])

      let inlineSlice = new Slice(Fragment.from(schema.text('Z', [codeMark()])), 0, 0)
      let sliceTr = state.tr.replaceSelection(inlineSlice)
      check.equal(sliceTr.steps.length, 2)
      let sliced = state.apply(sliceTr)
      check.deepEqual(sliced.selection.positions, [3, 6])
      check.deepEqual(labelsOfState(sliced), [null, null]) // slice carries its own marks
      check.deepEqual(textSegments(sliced.doc), [
        {text: 'a', marks: []},
        {text: 'Z', marks: ['code']},
        {text: 'bc', marks: []},
        {text: 'Z', marks: ['code']},
        {text: 'd', marks: []}
      ])

      // Open slice: rejected before any step.
      let openTr = state.tr
      let openSlice = new Slice(Fragment.from(schema.text('O')), 1, 0)
      check.throws(() => openTr.replaceSelection(openSlice), RangeError)
      check.equal(openTr.steps.length, 0)

      // Block-level slice: rejected before any step.
      let blockSliceTr = state.tr
      let blockSlice = new Slice(Fragment.from(schema.node('paragraph', null, schema.text('B'))), 0, 0)
      check.throws(() => blockSliceTr.replaceSelection(blockSlice), RangeError)
      check.equal(blockSliceTr.steps.length, 0)

      // Block-level node for replaceSelectionWith: rejected before any step.
      let blockNodeTr = state.tr
      check.throws(
        () => blockNodeTr.replaceSelectionWith(schema.node('paragraph', null, schema.text('P'))),
        RangeError
      )
      check.equal(blockNodeTr.steps.length, 0)

      // inheritMarks=false keeps the inserted node's own marks at every cursor.
      let markedState = multiState(doc, [2, 4], 0, [[emMark()], [strongMark()]])
      let coloredNode = schema.text('K', [colorMark('blue')])
      let kept = markedState.apply(markedState.tr.replaceSelectionWith(coloredNode, false))
      check.deepEqual(labelsOfState(kept), [['em'], ['strong']]) // slots untouched
      check.deepEqual(textSegments(kept.doc), [
        {text: 'a', marks: []},
        {text: 'K', marks: ['color:blue']},
        {text: 'bc', marks: []},
        {text: 'K', marks: ['color:blue']},
        {text: 'd', marks: []}
      ])

      // inheritMarks=true (default) uses each slot's format for the node.
      let inherited = markedState.apply(markedState.tr.replaceSelectionWith(schema.text('L')))
      check.deepEqual(textSegments(inherited.doc), [
        {text: 'a', marks: []},
        {text: 'L', marks: ['em']},
        {text: 'bc', marks: []},
        {text: 'L', marks: ['strong']},
        {text: 'd', marks: []}
      ])
    }
  },

  {
    group: 'formatting',
    name: 'setCursorMarks validates atomically, setSelection clears formats and rejected tr keeps working',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [2, 5, 8])

      // Wrong count and illegal entries throw RangeError.
      check.throws(() => state.tr.setCursorMarks([[strongMark()]]), RangeError)
      check.throws(() => state.tr.setCursorMarks([[strongMark()], 'bad', null]), RangeError)
      check.throws(() => state.tr.setCursorMarks([[strongMark()], [{}], null]), RangeError)
      check.throws(() => state.tr.setCursorMarks(null), RangeError)

      // A rejected call must not mutate the transaction.
      let tr = state.tr
      let before = tr.cursorMarks
      check.throws(() => tr.setCursorMarks([[strongMark()]]), RangeError)
      check.equal(tr.cursorMarks, before)
      check.deepEqual(labelsOfCursorMarks(tr.cursorMarks), [null, null, null])

      // The same transaction remains usable after the rejected call:
      // setStoredMarks broadcasts and insertText feeds all three cursors.
      let recovered = state.apply(tr.setStoredMarks([strongMark()]).insertText('Q'))
      check.deepEqual(recovered.selection.positions, [3, 7, 11])
      check.equal(recovered.selection.primary, 0)
      let qChunks = textSegments(recovered.doc).filter((s) => s.text === 'Q')
      check.equal(qChunks.length, 3)
      check.ok(qChunks.every((s) => s.marks.length === 1 && s.marks[0] === 'strong'))

      // Explicit setSelection to an ordinary selection discards the
      // pending multi formats and restores legacy single-cursor behavior.
      let single = recovered.apply(recovered.tr.setSelection(TextSelection.create(recovered.doc, 1)))
      check.ok(single.selection instanceof TextSelection)
      check.equal(single.cursorMarks, null)
      let typed = single.apply(single.tr.insertText('Z'))
      check.equal(typed.doc.textContent, 'ZaQbcdQefgQhij')
      check.ok(typed.selection instanceof TextSelection)
    }
  },

  {
    group: 'formatting',
    name: 'ordinary TextSelection, NodeSelection and AllSelection keep their legacy behavior',
    run(check) {
      let doc = schema.node('doc', null, [
        schema.node('paragraph', null, [schema.text('abcd', [strongMark()])])
      ])
      let state = EditorState.create({doc, selection: TextSelection.create(doc, 2)})
      check.equal(state.cursorMarks, null)

      let next = state.apply(state.tr.addStoredMark(emMark()).insertText('X'))
      check.equal(next.doc.textContent, 'aXbcd')
      check.deepEqual(next.doc.nodeAt(2).marks.map((m) => m.type.name), ['strong', 'em'])

      next = next.apply(next.tr.insertText('Y'))
      check.equal(next.doc.textContent, 'aXYbcd')
      check.equal(next.selection.head, 4)
      check.deepEqual(next.doc.nodeAt(3).marks.map((m) => m.type.name), ['strong', 'em'])

      // Old state remains independent.
      check.equal(state.doc.textContent, 'abcd')
      check.equal(state.selection.head, 2)
      check.equal(state.storedMarks, null)
      check.ok(!Object.prototype.hasOwnProperty.call(state.toJSON(), 'cursorMarks'))

      let nodeState = EditorState.create({doc, selection: NodeSelection.create(doc, 0)})
      check.ok(nodeState.selection instanceof NodeSelection)
      check.equal(nodeState.cursorMarks, null)
      let nodeRestored = EditorState.fromJSON({schema}, nodeState.toJSON())
      check.ok(nodeRestored.selection instanceof NodeSelection)

      let allState = EditorState.create({doc, selection: new AllSelection(doc)})
      check.ok(allState.selection instanceof AllSelection)
      check.equal(allState.cursorMarks, null)
      let allRestored = EditorState.fromJSON({schema}, allState.toJSON())
      check.ok(allRestored.selection instanceof AllSelection)

      // setCursorMarks is only valid for a multi-cursor selection.
      check.throws(() => nodeState.tr.setCursorMarks([[]]), RangeError)
      check.throws(() => allState.tr.setCursorMarks([[]]), RangeError)
    }
  },

  // -------------------------------------------------------------- persistence
  {
    group: 'persistence',
    name: 'state JSON round trip preserves multiText selection and per-slot cursorMarks',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [2, 5, 8], 0, [
        [strongMark(), colorMark('blue')],
        null,
        [codeMark()]
      ])

      let json = state.toJSON()
      check.deepEqual(json.selection, {type: 'multiText', positions: [2, 5, 8], primary: 0})
      check.ok(Array.isArray(json.cursorMarks))
      let blueAttrs = Object.assign(Object.create(null), {value: 'blue'})
      check.deepEqual(json.cursorMarks, [
        [{type: 'strong'}, {type: 'color', attrs: blueAttrs}],
        null,
        [{type: 'code'}]
      ])

      // Both direct and stringified JSON round trips.
      for (let raw of [json, JSON.parse(JSON.stringify(json))]) {
        let restored = EditorState.fromJSON({schema}, raw)
        check.ok(restored.selection instanceof MultiTextSelection)
        check.ok(restored.selection.eq(state.selection))
        check.deepEqual(labelsOfState(restored), [
          ['strong', 'color:blue'], null, ['code']
        ])
        check.ok(restored.cursorMarks[0][1].eq(state.cursorMarks[0][1]))
        check.equal(restored.storedMarks.length, 2) // primary slot projection
        check.deepEqual(restored.storedMarks.map(markLabel), ['strong', 'color:blue'])

        let typed = restored.apply(restored.tr.insertText('Z'))
        check.deepEqual(labelsOfState(typed), [
          ['strong', 'color:blue'], null, ['code']
        ])
      }
    }
  },

  {
    group: 'persistence',
    name: 'JSON without cursorMarks broadcasts legacy storedMarks; cursorMarks wins when present',
    run(check) {
      let doc = plainDoc('abcd')
      let state = multiState(doc, [2, 4], 0, [[strongMark()], [emMark()]])

      let legacyJson = state.toJSON()
      delete legacyJson.cursorMarks
      legacyJson.storedMarks = [codeMark().toJSON()]
      let broadcast = EditorState.fromJSON({schema}, legacyJson)
      check.ok(broadcast.selection instanceof MultiTextSelection)
      check.deepEqual(broadcast.selection.positions, [2, 4])
      check.deepEqual(labelsOfState(broadcast), [['code'], ['code']])
      check.deepEqual(broadcast.storedMarks.map(markLabel), ['code'])

      // When cursorMarks is present it is authoritative even if a
      // storedMarks projection is also serialized.
      let authoritativeJson = state.toJSON()
      authoritativeJson.storedMarks = [codeMark().toJSON()]
      let authoritative = EditorState.fromJSON({schema}, authoritativeJson)
      check.deepEqual(labelsOfState(authoritative), [['strong'], ['em']])
      check.deepEqual(authoritative.storedMarks.map(markLabel), ['strong'])
    }
  },

  {
    group: 'persistence',
    name: 'multi-text bookmark maps through edits and resolves with merge semantics',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [2, 5, 9], 0, [[strongMark()], [emMark()], [codeMark()]])

      // Simple shift mapping.
      let bookmark = state.selection.getBookmark()
      let shiftTr = state.tr.insertText('Z', 1)
      let shifted = state.apply(shiftTr)
      let resolved = bookmark.map(shiftTr.mapping).resolve(shiftTr.doc)
      check.ok(resolved instanceof MultiTextSelection)
      check.ok(resolved.eq(shifted.selection))
      check.deepEqual(resolved.positions, [3, 6, 10])
      check.equal(resolved.primary, 0)

      // Mapping through a merge and resolving applies the same survivor rule.
      let mergeState = multiState(doc, [3, 5, 9], 2)
      let mergeBookmark = mergeState.selection.getBookmark()
      let mergeTr = mergeState.tr.deleteRange(3, 5)
      let merged = mergeState.apply(mergeTr)
      let mergeResolved = mergeBookmark.map(mergeTr.mapping).resolve(mergeTr.doc)
      check.ok(mergeResolved instanceof MultiTextSelection)
      check.ok(mergeResolved.eq(merged.selection))
      check.deepEqual(mergeResolved.positions, [3, 7])
      check.equal(mergeResolved.primary, 1)
    }
  },

  {
    group: 'persistence',
    name: 'reconfigure, apply and caller arrays preserve slot correspondence and old state stays independent',
    run(check) {
      let doc = plainDoc('abcdefghij')
      let state = multiState(doc, [2, 5, 8], 0, [[strongMark()], null, [colorMark('blue')]])

      // reconfigure keeps the built-in fields (including cursorMarks).
      let plugin = new Plugin({key: new PluginKey('multi-cursor-probe')})
      let reconfigured = state.reconfigure({plugins: [plugin]})
      check.equal(reconfigured.cursorMarks, state.cursorMarks)
      check.ok(reconfigured.selection.eq(state.selection))
      let afterReconfigure = reconfigured.apply(reconfigured.tr.insertText('U'))
      check.deepEqual(afterReconfigure.selection.positions, [3, 7, 11])
      check.deepEqual(labelsOfState(afterReconfigure), [['strong'], null, ['color:blue']])
      // The explicitly formatted U's stay separate chunks; the inherited
      // (null) middle U is plain and merges into the surrounding plain text.
      check.equal(afterReconfigure.doc.textContent, 'aUbcdUefgUhij')
      let resegments = textSegments(afterReconfigure.doc)
      check.deepEqual(resegments, [
        {text: 'a', marks: []},
        {text: 'U', marks: ['strong']},
        {text: 'bcdUefg', marks: []},
        {text: 'U', marks: ['color:blue']},
        {text: 'hij', marks: []}
      ])

      // Applying new transactions never mutates the old state.
      let snapshot = {
        text: state.doc.textContent,
        positions: state.selection.positions.slice(),
        marks: labelsOfState(state)
      }
      let changed = state.apply(state.tr.setCursorMarks([[codeMark()], [emMark()], [strongMark()]]))
      changed = changed.apply(changed.tr.insertText('A'))
      check.equal(state.doc.textContent, snapshot.text)
      check.deepEqual(state.selection.positions, snapshot.positions)
      check.deepEqual(labelsOfState(state), snapshot.marks)

      // The old state can still branch into its own three-cursor transaction.
      let branch = state.apply(state.tr.insertText('B'))
      check.equal(branch.doc.textContent, 'aBbcdBefgBhij')
      check.deepEqual(branch.selection.positions, [3, 7, 11])
      check.deepEqual(labelsOfState(branch), snapshot.marks)

      // Caller-provided arrays are copied and later mutation is isolated.
      let callerValues = [[strongMark()], null, [codeMark()]]
      let isolated = EditorState.create({
        doc,
        selection: MultiTextSelection.create(doc, [2, 5, 8]),
        cursorMarks: callerValues
      })
      callerValues[0].push(emMark())
      callerValues[2].push(strongMark())
      check.deepEqual(labelsOfState(isolated), [['strong'], null, ['code']])

      // setCursorMarks also copies its input and validates the slot count.
      let twoCursor = multiState(doc, [2, 5])
      let values = [[strongMark()], [emMark()]]
      let tr = twoCursor.tr.setCursorMarks(values)
      values[0].push(codeMark())
      check.deepEqual(labelsOfCursorMarks(tr.cursorMarks), [['strong'], ['em']])
      check.throws(() => twoCursor.tr.setCursorMarks([[strongMark()]]), RangeError)
    }
  }
]
