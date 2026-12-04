'use strict'
// Tests for cm.queueExternalEdit with the CodeMirror 5 textarea input
// style and IME composition. Uses Node's built-in test runner and the
// jsdom instance shipped in support/tools, loading the *built*
// lib/codemirror.js via support/dom-env.cjs. Every input is driven by
// real DOM events dispatched on the hidden textarea; assertions are
// synchronous/event-driven (no timing-based waits).

const {test, before, after} = require('node:test')
const assert = require('node:assert/strict')
const {createEnv} = require('../support/dom-env.cjs')

const env = createEnv()
const {window: w, CodeMirror: CM} = env
// jsdom does not implement window.focus(); CodeMirror calls it in
// cm.focus(). The textarea itself still gets a real focus()/focus event.
w.focus = () => {}

after(() => { env.close() })

// ---- event / editor helpers -------------------------------------------------

let hostSeq = 0
function makeEditor(value, options) {
  const host = w.document.createElement('div')
  host.setAttribute('data-test-host', String(++hostSeq))
  w.document.body.appendChild(host)
  const cm = CM(host, Object.assign({value, inputStyle: 'textarea'}, options || {}))
  const te = cm.getInputField()
  cm.focus()
  return {cm, te, host, w}
}

function compositionStart(te, data) {
  te.dispatchEvent(new w.CompositionEvent('compositionstart', {bubbles: true, data: data || ''}))
}

// Simulate one candidate update: the IME (or test harness) updates the
// textarea value and selection, then fires a plain input event. The
// normal TextareaInput.poll diffing does the rest.
function candidateInput(te, value, selCh) {
  te.value = value
  const ch = selCh == null ? value.length : selCh
  try { te.setSelectionRange(ch, ch) } catch (e) { /* jsdom clamps */ }
  te.dispatchEvent(new w.Event('input', {bubbles: true}))
}

function compositionEnd(te, data) {
  te.dispatchEvent(new w.CompositionEvent('compositionend', {bubbles: true, data: data == null ? '' : data}))
}

function escapeKey(te) {
  te.dispatchEvent(new w.KeyboardEvent('keydown', {
    key: 'Escape', keyCode: 27, which: 27, bubbles: true, cancelable: true
  }))
}

function staleCompositionInput(te, inputType, value) {
  te.value = value
  te.dispatchEvent(new w.InputEvent('input', {bubbles: true, inputType}))
}

function plainInput(te, value, selCh) {
  te.value = value
  const ch = selCh == null ? value.length : selCh
  try { te.setSelectionRange(ch, ch) } catch (e) {}
  te.dispatchEvent(new w.Event('input', {bubbles: true}))
}

const pos = (line, ch) => CM.Pos(line, ch)
const cursorOf = cm => { const c = cm.getCursor(); return {line: c.line, ch: c.ch} }
// CodeMirror runs inside the jsdom realm, so its plain objects/arrays
// carry that realm's prototypes; normalize before deepStrictEqual.
const json = v => JSON.parse(JSON.stringify(v))
const waitPromise = p => p.then(r => ({resolved: true, r}), e => ({resolved: false, e}))

function recordChanges(cm) {
  const events = []
  cm.on('change', (editor, change) => {
    events.push({
      origin: change.origin,
      from: {line: change.from.line, ch: change.from.ch},
      to: {line: change.to.line, ch: change.to.ch},
      text: Array.from(change.text),
      value: editor.getValue(),
      cursor: (() => { const c = editor.getCursor(); return {line: c.line, ch: c.ch} })()
    })
  })
  return events
}

// ---- 1. The exact process from the task statement ---------------------------

test('spec scenario: queued edits land after composition commit in order', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  const changes = recordChanges(cm)
  cm.setCursor(1, 1) // between the two B's on the second line
  cm.clearHistory()

  compositionStart(te)
  assert.equal(cm.display.input.composing && cm.display.input.composing.start.line, 1)
  assert.equal(cm.display.input.composing.start.ch, 1)

  candidateInput(te, 'z')
  assert.equal(cm.getValue(), 'aa\nBzB\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})
  assert.deepEqual(changes.map(e => e.origin), ['*compose'])
  assert.deepEqual(changes[0].text, ['z'])

  // Two batches are queued while the IME is still choosing candidates.
  const pCc = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])
  const pPrefix = cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 0), text: '!\n', expected: ''}
  ])

  // Queueing must not touch document, selection or the hidden textarea,
  // and must not emit change callbacks early.
  assert.equal(cm.getValue(), 'aa\nBzB\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})
  assert.equal(te.value, 'z')
  assert.ok(!changes.some(e => e.origin === 'external-edit'))

  // Candidate moves from `z` to `中` (one UTF-16 unit, like the spec).
  candidateInput(te, '中')
  assert.equal(cm.getValue(), 'aa\nB中B\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})
  assert.deepEqual(changes.map(e => e.origin), ['*compose', '*compose'])
  assert.deepEqual(changes[1].text, ['中'])
  assert.ok(!changes.some(e => e.origin === 'external-edit'))

  compositionEnd(te, '中')

  const [rCc, rPrefix] = await Promise.all([pCc, pPrefix])
  assert.deepEqual(json(rCc), {status: 'applied', reason: 'applied'})
  assert.deepEqual(json(rPrefix), {status: 'applied', reason: 'applied'})

  // Final text and cursor following the committed hanzi (shifted one
  // line down by the `!\n` prefix batch).
  assert.equal(cm.getValue(), '!\naa\nB中B\nCC')
  assert.deepEqual(cursorOf(cm), {line: 2, ch: 2})
  const sel = cm.listSelections()
  assert.equal(sel.length, 1)
  assert.deepEqual({line: sel[0].head.line, ch: sel[0].head.ch}, {line: 2, ch: 2})
  assert.equal(cm.getSelection(), '')

  // Change event order: the whole composition (two candidate updates,
  // merged in history) first, then batch 1, then batch 2.
  assert.deepEqual(changes.map(e => e.origin),
    ['*compose', '*compose', 'external-edit', 'external-edit'])
  assert.deepEqual(changes[2].text, ['CC'])
  assert.deepEqual(changes[3].text, ['!', ''])
  // The external change callbacks saw the document evolve per batch.
  assert.equal(changes[2].value, 'aa\nB中B\nCC')
  assert.equal(changes[3].value, '!\naa\nB中B\nCC')

  // Each successful external batch is its own undo record, separate
  // from the single composition record; undo/redo restore text and
  // cursor in actual landing order.
  assert.deepEqual(json(cm.historySize()), {undo: 3, redo: 0})

  cm.undo() // undo prefix batch (!\n)
  assert.equal(cm.getValue(), 'aa\nB中B\nCC')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})

  cm.undo() // undo CC batch
  assert.equal(cm.getValue(), 'aa\nB中B\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})

  cm.undo() // undo the whole composition
  assert.equal(cm.getValue(), 'aa\nBB\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 1})

  cm.redo()
  assert.equal(cm.getValue(), 'aa\nB中B\ncc')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})
  cm.redo()
  assert.equal(cm.getValue(), 'aa\nB中B\nCC')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 2})
  cm.redo()
  assert.equal(cm.getValue(), '!\naa\nB中B\nCC')
  assert.deepEqual(cursorOf(cm), {line: 2, ch: 2})
})

// ---- 2. Same-position inserts in different batches keep enqueue order --------

test('same-position zero-width inserts across batches appear in enqueue order', async () => {
  const {cm, te} = makeEditor('x\ny')
  const changes = recordChanges(cm)
  cm.setCursor(0, 0)
  cm.clearHistory()

  compositionStart(te)
  candidateInput(te, 'q') // composition at (0,0): q inserted before x

  const pA = cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 0), text: 'A', expected: ''}
  ])
  const pB = cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 0), text: 'B', expected: ''}
  ])
  compositionEnd(te, 'q')

  const [rA, rB] = await Promise.all([pA, pB])
  assert.equal(rA.status, 'applied')
  assert.equal(rB.status, 'applied')
  // A lands first at the point; B is rebased past A and lands after it.
  assert.equal(cm.getValue(), 'qx\nABy')
  const ext = changes.filter(e => e.origin === 'external-edit')
  assert.deepEqual(ext.map(e => e.text), [['A'], ['B']])
  assert.equal(ext[0].value, 'qx\nAy')
  assert.equal(ext[1].value, 'qx\nABy')
})

// ---- 3. A later batch whose range is covered by an earlier batch conflicts --

test('queued range covered by previous batch conflicts; later batches continue', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  const changes = recordChanges(cm)
  cm.setCursor(1, 1)
  cm.clearHistory()

  compositionStart(te)
  candidateInput(te, 'z')
  candidateInput(te, '中')

  const pA = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'XX', expected: 'cc'}
  ])
  // Same locating range as A but a later batch: A's replacement covers it.
  const pB = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'YY', expected: 'cc'}
  ])
  // A batch after the failing one must still run.
  const pC = cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 2), text: 'AA', expected: 'aa'}
  ])
  compositionEnd(te, '中')

  const [rA, rB, rC] = await Promise.all([pA, pB, pC])
  assert.equal(rA.status, 'applied', JSON.stringify(rA))
  assert.equal(rB.status, 'conflict', JSON.stringify(rB))
  assert.match(rB.reason, /covered/i)
  assert.equal(rC.status, 'applied', JSON.stringify(rC))

  // B wrote nothing; no clipping/relocation to another coordinate.
  assert.equal(cm.getValue(), 'AA\nB中B\nXX')
  const ext = changes.filter(e => e.origin === 'external-edit').map(e => e.text.join('|'))
  assert.deepEqual(ext, ['XX', 'AA'])
})

// ---- 4. Esc cancels the candidate and still drains the queue ----------------

test('Escape cancels candidate restoring text/selection and processes queue', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  const changes = recordChanges(cm)
  cm.setCursor(1, 1)
  cm.clearHistory()

  compositionStart(te)
  candidateInput(te, 'z')
  candidateInput(te, '中')
  assert.equal(cm.getValue(), 'aa\nB中B\ncc')

  const pQ = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])

  escapeKey(te) // browser-equivalent Esc cancellation path

  const rQ = await pQ
  assert.equal(rQ.status, 'applied', JSON.stringify(rQ))
  // Candidate discarded, pre-composition text and cursor restored;
  // the waiting batch still landed on the current Doc.
  assert.equal(cm.getValue(), 'aa\nBB\nCC')
  assert.deepEqual(cursorOf(cm), {line: 1, ch: 1})
  assert.equal(cm.display.input.composing, null)
  assert.equal(cm.getAllMarks().length, 0)
  assert.ok(changes.some(e => e.origin === 'external-edit-cancel'))
  assert.ok(changes.some(e => e.origin === 'external-edit' && e.text[0] === 'CC'))

  // A late compositionend after the Escape tear-down is a no-op.
  compositionEnd(te, '中')
  assert.equal(cm.getValue(), 'aa\nBB\nCC')
})

// ---- 5. swapDoc during composition: cancel requests, isolate late events ---

test('swapDoc tears down old session, cancels queue and rejects late IME events', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  cm.setCursor(1, 1)
  cm.clearHistory()

  compositionStart(te)
  candidateInput(te, 'z')
  candidateInput(te, '中')

  const pOld = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])

  const fileB = new CM.Doc('new file')
  const oldDoc = cm.swapDoc(fileB)

  const rOld = await pOld
  assert.equal(rOld.status, 'cancelled', JSON.stringify(rOld))
  assert.match(rOld.reason, /swapped|document/i)

  // Editor now shows the new file; the old Doc had its candidate
  // discarded and its pre-composition selection restored.
  assert.equal(cm.getDoc(), fileB)
  assert.equal(cm.getValue(), 'new file')
  assert.equal(oldDoc.getValue(), 'aa\nBB\ncc')
  const oldCursor = oldDoc.getCursor()
  assert.deepEqual({line: oldCursor.line, ch: oldCursor.ch}, {line: 1, ch: 1})
  assert.equal(oldDoc.getAllMarks().length, 0)
  assert.equal(cm.display.input.composing, null)

  // Late events from the old session must not bring old content in.
  compositionEnd(te, '中')
  staleCompositionInput(te, 'insertCompositionText', '中')
  staleCompositionInput(te, 'insertFromComposition', '中')
  assert.equal(cm.getValue(), 'new file')
  assert.deepEqual(cursorOf(cm), {line: 0, ch: 0})

  // Normal typing in the new file works through the same textarea.
  cm.setCursor(0, 'new file'.length)
  plainInput(te, '!', 1)
  assert.equal(cm.getValue(), 'new file!')
  assert.deepEqual(cursorOf(cm), {line: 0, ch: 9})

  // A fresh compositionstart lifts the stale-event guard.
  cm.display.input.reset()
  compositionStart(te)
  candidateInput(te, 'y')
  assert.equal(cm.getValue(), 'new file!y')
  assert.ok(cm.display.input.composing)
  compositionEnd(te, 'y')
  assert.equal(cm.display.input.composing, null)
  assert.equal(cm.getValue(), 'new file!y')
})

// ---- 6. Two editor instances are fully independent ---------------------------

test('two editor instances have independent composition and queues', async () => {
  const a = makeEditor('aa\nBB\ncc')
  const b = makeEditor('hello\nworld')
  const changesA = recordChanges(a.cm)
  const changesB = recordChanges(b.cm)

  a.cm.setCursor(1, 1)
  a.cm.focus() // refocus A after B's constructor focused B
  a.cm.clearHistory()
  b.cm.clearHistory()

  compositionStart(a.te)
  candidateInput(a.te, 'z')
  const pA = a.cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])
  let aSettled = false
  pA.then(() => { aSettled = true })

  // B processes an edit immediately through the same entry while A
  // is mid-composition with a waiting batch.
  const rB = await b.cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 5), text: 'WORLD', expected: 'world'}
  ])
  assert.equal(rB.status, 'applied')
  assert.equal(b.cm.getValue(), 'hello\nWORLD')
  assert.deepEqual(changesB.map(e => e.origin), ['external-edit'])
  assert.equal(aSettled, false)
  assert.equal(a.cm.getValue(), 'aa\nBzB\ncc')
  assert.ok(!changesA.some(e => e.origin === 'external-edit'))

  candidateInput(a.te, '中')
  compositionEnd(a.te, '中')
  const rA = await pA
  assert.equal(rA.status, 'applied')
  assert.equal(aSettled, true)
  assert.equal(a.cm.getValue(), 'aa\nB中B\nCC')
  assert.equal(b.cm.getValue(), 'hello\nWORLD')
  assert.deepEqual(changesA.map(e => e.origin), ['*compose', '*compose', 'external-edit'])
  assert.deepEqual(changesB.map(e => e.origin), ['external-edit'])
})

// ---- 7. Candidate with emoji and newline moves queued ranges correctly ------

test('queued ranges track emoji and multi-line candidate replacements', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  cm.setCursor(1, 1)
  cm.clearHistory()

  compositionStart(te)
  candidateInput(te, 'z') // BzB: second B now at ch 2

  const pLine3 = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])
  // The second B of the original BB, seen at (1,2)-(1,3) after `z`.
  const pSecondB = cm.queueExternalEdit([
    {from: pos(1, 2), to: pos(1, 3), text: 'X', expected: 'B'}
  ])

  // Candidate becomes an emoji (2 UTF-16 units) plus a newline.
  candidateInput(te, '😀\nQ')
  assert.equal(cm.getValue(), 'aa\nB😀\nQB\ncc')

  compositionEnd(te, '😀\nQ')
  const [r1, r2] = await Promise.all([pLine3, pSecondB])
  assert.equal(r1.status, 'applied', JSON.stringify(r1))
  assert.equal(r2.status, 'applied', JSON.stringify(r2))
  assert.equal(cm.getValue(), 'aa\nB😀\nQX\nCC')
  // Cursor follows the candidate end and then the second batch edit.
  assert.deepEqual(cursorOf(cm), {line: 2, ch: 2})
})

// ---- 8. Validation: overlap, same-point inserts, bounds, expected, touch ---

test('batch validation conflicts are whole-batch and do not write', async () => {
  const {cm} = makeEditor('abc')
  const changes = recordChanges(cm)
  cm.clearHistory()

  const rOverlap = await cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 2), text: 'X', expected: 'ab'},
    {from: pos(0, 1), to: pos(0, 3), text: 'Y', expected: 'bc'}
  ])
  assert.equal(rOverlap.status, 'conflict')
  assert.match(rOverlap.reason, /overlap/i)

  const rSamePoint = await cm.queueExternalEdit([
    {from: pos(0, 1), to: pos(0, 1), text: 'X', expected: ''},
    {from: pos(0, 1), to: pos(0, 1), text: 'Y', expected: ''}
  ])
  assert.equal(rSamePoint.status, 'conflict')
  assert.match(rSamePoint.reason, /overlap/i)

  const rBounds = await cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 99), text: 'X', expected: 'abc'}
  ])
  assert.equal(rBounds.status, 'conflict')
  assert.match(rBounds.reason, /bounds|out of bounds/i)

  const rNegative = await cm.queueExternalEdit([
    {from: pos(0, -1), to: pos(0, 2), text: 'X', expected: 'ab'}
  ])
  assert.equal(rNegative.status, 'conflict')
  assert.match(rNegative.reason, /bounds|invalid/i)

  const rExpected = await cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 3), text: 'Z', expected: 'zzz'}
  ])
  assert.equal(rExpected.status, 'conflict')
  assert.match(rExpected.reason, /expected/i)

  const rBadItem = await cm.queueExternalEdit([{from: pos(0, 0), to: pos(0, 1), text: 42, expected: 'a'}])
  assert.equal(rBadItem.status, 'conflict')

  // Nothing was written and no change events were emitted.
  assert.equal(cm.getValue(), 'abc')
  assert.equal(changes.length, 0)
  assert.deepEqual(json(cm.historySize()), {undo: 0, redo: 0})
})

test('composition touch rules: empty candidate point and endpoints', async () => {
  const {cm, te} = makeEditor('aa\nBB\ncc')
  cm.setCursor(1, 1)
  cm.clearHistory()
  compositionStart(te) // no candidate yet: protected point is (1,1)

  // Zero-width insert exactly at the not-yet-candidate position.
  const rPoint = await cm.queueExternalEdit([
    {from: pos(1, 1), to: pos(1, 1), text: 'Q', expected: ''}
  ])
  assert.equal(rPoint.status, 'conflict')
  assert.match(rPoint.reason, /composition/i)

  // A range covering the protected point.
  const rCover = await cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 2), text: 'QQ', expected: 'BB'}
  ])
  assert.equal(rCover.status, 'conflict')
  assert.match(rCover.reason, /composition/i)

  // An unrelated batch is queueable.
  const pSafe = cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'CC', expected: 'cc'}
  ])

  candidateInput(te, 'z') // composition span now [(1,1),(1,2)]

  // Zero-width points at either endpoint count as touching.
  const rEnd = await cm.queueExternalEdit([
    {from: pos(1, 2), to: pos(1, 2), text: 'Q', expected: ''}
  ])
  assert.equal(rEnd.status, 'conflict')
  assert.match(rEnd.reason, /composition/i)
  const rStart = await cm.queueExternalEdit([
    {from: pos(1, 1), to: pos(1, 1), text: 'Q', expected: ''}
  ])
  assert.equal(rStart.status, 'conflict')
  assert.match(rStart.reason, /composition/i)

  // A mixed batch with one touching item is rejected wholesale even
  // though its other item is fine and was never queued.
  const rMixed = await cm.queueExternalEdit([
    {from: pos(2, 0), to: pos(2, 2), text: 'DD', expected: 'cc'},
    {from: pos(1, 2), to: pos(1, 2), text: 'Q', expected: ''}
  ])
  assert.equal(rMixed.status, 'conflict')
  assert.match(rMixed.reason, /composition/i)

  compositionEnd(te, 'z')
  const rSafe = await pSafe
  assert.equal(rSafe.status, 'applied')
  // Only the safe batch landed; all conflict batches wrote nothing.
  assert.equal(cm.getValue(), 'aa\nBzB\nCC')
})

// ---- 9. No composition: same entry applies immediately, one undo record -

test('outside composition queueExternalEdit applies immediately and batches share history', async () => {
  const {cm} = makeEditor('abc')
  const changes = recordChanges(cm)
  cm.clearHistory()

  const p = cm.queueExternalEdit([
    {from: pos(0, 1), to: pos(0, 2), text: 'Y', expected: 'b'},
    {from: pos(0, 0), to: pos(0, 1), text: 'Z', expected: 'a'}
  ])
  const r = await p
  assert.deepEqual(json(r), {status: 'applied', reason: 'applied'})
  // Right-to-left application of the two non-overlapping items.
  assert.equal(cm.getValue(), 'ZYc')
  assert.equal(changes.length, 2)
  // The whole call is a single undo record.
  assert.deepEqual(json(cm.historySize()), {undo: 1, redo: 0})
  cm.undo()
  assert.equal(cm.getValue(), 'abc')
  cm.redo()
  assert.equal(cm.getValue(), 'ZYc')

  // A conflict on the immediate path is also atomic and synchronous-ish.
  const rConflict = await cm.queueExternalEdit([
    {from: pos(0, 0), to: pos(0, 1), text: 'X', expected: 'WRONG'}
  ])
  assert.equal(rConflict.status, 'conflict')
  assert.equal(cm.getValue(), 'ZYc')
})

// ---- 10. Bound Doc follows the call-time Doc, not the displayed one -------

test('requests bind to the Doc captured at call time', async () => {
  const {cm, te} = makeEditor('aaa\nbbb')
  cm.setCursor(0, 0)
  cm.clearHistory()
  compositionStart(te)
  candidateInput(te, 'z')

  const pBound = cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 3), text: 'BBB', expected: 'bbb'}
  ])

  const other = new CM.Doc('different\ncontent')
  cm.swapDoc(other) // the waiting request is cancelled against old Doc
  const r = await pBound
  assert.equal(r.status, 'cancelled')
  assert.equal(cm.getValue(), 'different\ncontent')

  // A new request on the current editor binds to the new Doc and
  // applies immediately (no composition session after the swap).
  const rNow = await cm.queueExternalEdit([
    {from: pos(1, 0), to: pos(1, 7), text: 'CONTENT', expected: 'content'}
  ])
  assert.equal(rNow.status, 'applied')
  assert.equal(cm.getValue(), 'different\nCONTENT')
})
