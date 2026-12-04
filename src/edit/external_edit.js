// External edit queue for the textarea input style.
//
// `cm.queueExternalEdit(batch)` accepts a batch of
// `{from, to, text, expected}` edits (Pos coordinates in UTF-16
// units, exactly like the rest of CodeMirror). When no composition
// is active the batch is validated and applied immediately through
// the normal change/history flow. While an IME composition is in
// progress the batch is only validated and then parked: the document,
// selection and hidden textarea are untouched, and no change event is
// emitted early. Queued ranges are rebased through the real candidate
// replacements. Once the composition commits (or is cancelled, or
// the document is swapped away) the queue is drained in call order,
// re-checking every batch's `expected` against the current document.
//
// A batch is all-or-nothing: any validation failure rejects the whole
// batch with `conflict`; a failed batch leaves the document alone and
// later batches still run. Requests are bound to the Doc that was
// current when they were created; swapping the editor to another Doc
// settles the waiting requests as `cancelled` and never writes them
// into the newly displayed document.

import { runInOp } from "../display/operations.js"
import { changeEnd } from "../model/change_measurement.js"
import { makeChange } from "../model/changes.js"
import { cmp, copyPos, Pos } from "../line/pos.js"

const APPLIED = "applied"
const CANCELLED_SWAP = "cancelled: bound document was swapped out"
const REASON_INVALID = "conflict: invalid edit batch"
const REASON_OVERLAP = "conflict: ranges overlap within the batch"
const REASON_BOUNDS = "conflict: range is out of bounds"
const REASON_EXPECTED = "conflict: expected text does not match"
const REASON_COMPOSITION = "conflict: range touches the active composition"
const REASON_COVERED = "conflict: range is covered by an earlier batch"

const EXTERNAL_ORIGIN = "external-edit"
const CANCEL_ORIGIN = "external-edit-cancel"

// Per-editor queue state. CodeMirror instances are the natural
// isolation boundary: two editors never share a queue.
const states = new WeakMap()

function getState(cm) {
  let s = states.get(cm)
  if (!s) {
    s = {
      queue: [],        // batches waiting for the active composition to end
      session: null,    // {doc, start: Pos} for the live composition
      batchSeq: 0
    }
    states.set(cm, s)
    installCompositionRebase(cm, s)
  }
  return s
}

// Map a position from the coordinate frame before `change` to the
// frame after it. This is the same mapping the selection machinery
// uses (adjustForChange), kept local so queue rebasing has no
// dependency on selection state.
function mapThroughChange(pos, change) {
  if (cmp(pos, change.from) < 0) return copyPos(pos)
  if (cmp(pos, change.to) <= 0) return copyPos(changeEnd(change))
  let line = pos.line + change.text.length - (change.to.line - change.from.line) - 1
  let ch = pos.ch
  if (pos.line == change.to.line)
    ch += changeEnd(change).ch - change.to.ch
  return Pos(line, ch)
}

// Rebase every queued item whenever a real composition change is
// applied to the document. Only `*compose` origins belong to the live
// candidate session; our own flushed batches use another origin and
// are rebased explicitly between batches instead.
function installCompositionRebase(cm, s) {
  cm.on("change", (_cm, change) => {
    if (!s.session || !change || !change.origin) return
    if (change.origin.charAt(0) !== "*") return
    for (let i = 0; i < s.queue.length; i++) {
      let batch = s.queue[i]
      if (batch.blockedReason) continue
      for (let j = 0; j < batch.items.length; j++) {
        let item = batch.items[j]
        item.from = mapThroughChange(item.from, change)
        item.to = mapThroughChange(item.to, change)
      }
    }
  })
}

function isPos(p) {
  return !!p && typeof p.line === "number" && isFinite(p.line) &&
         typeof p.ch === "number" && isFinite(p.ch)
}

// Copy and normalize one caller-supplied item. Positions are copied so
// later mutation of the caller's objects cannot corrupt the queue.
function normalizeItem(raw) {
  if (!raw || typeof raw !== "object") return {error: REASON_INVALID}
  if (!isPos(raw.from) || !isPos(raw.to)) return {error: REASON_INVALID}
  if (typeof raw.text !== "string" || typeof raw.expected !== "string")
    return {error: REASON_INVALID}
  let from = copyPos(raw.from), to = copyPos(raw.to)
  if (cmp(to, from) < 0) { let tmp = from; from = to; to = tmp }
  return {from, to, text: raw.text, expected: raw.expected}
}

// Two intervals in one call may not overlap. Adjacent (end == start)
// non-empty ranges are disjoint edits; two zero-width inserts at the
// exact same point are ambiguous and rejected.
function batchesOverlap(items) {
  let sorted = items.slice().sort((a, b) => cmp(a.from, b.from) || cmp(a.to, b.to))
  for (let i = 1; i < sorted.length; i++) {
    let prev = sorted[i - 1], cur = sorted[i]
    if (cmp(prev.to, cur.from) > 0) return true
    if (cmp(prev.to, cur.from) === 0 &&
        cmp(prev.from, prev.to) === 0 && cmp(cur.from, cur.to) === 0)
      return true
  }
  return false
}

function positionInBounds(doc, pos) {
  if (pos.line < doc.first || pos.line > doc.lastLine()) return false
  let line = doc.getLineHandle(pos.line)
  if (!line || pos.ch < 0 || pos.ch > line.text.length) return false
  return true
}

// The protected composition span in current document coordinates.
// The composition marker is unconnected while the candidate is still
// empty (CodeMirror only attaches zero-width markers with
// clearWhenEmpty: false), so fall back to the recorded start point --
// that position itself is protected before the first candidate exists.
function compositionSpan(composing, session) {
  if (composing && composing.range) {
    let found = composing.range.find()
    if (found && found.from && found.to) return {from: found.from, to: found.to}
  }
  let start = session && session.start || (composing && composing.start)
  if (start) return {from: copyPos(start), to: copyPos(start)}
  return null
}

// Touch test against the composition interval. For a zero-width queued
// point the closed interval is used, so either endpoint of the
// composition range counts as touching; non-empty ranges conflict only
// when their text spans actually intersect (adjacent ranges are fine).
function itemTouchesComposition(item, span) {
  let zero = cmp(item.from, item.to) === 0
  if (zero)
    return cmp(item.from, span.from) >= 0 && cmp(item.from, span.to) <= 0
  return cmp(item.from, span.to) < 0 && cmp(span.from, item.to) < 0
}

// Coverage test used when rebasing a later batch through an earlier
// successfully applied batch. A zero-width applied insertion never
// covers a locating range (it only shifts positions); a non-empty
// replacement covers any intersecting pending range, including
// zero-width points at either endpoint.
function itemCoveredByChange(item, change) {
  if (cmp(change.from, change.to) === 0) return false
  if (cmp(item.from, item.to) === 0) {
    let p = item.from
    return cmp(p, change.from) >= 0 && cmp(p, change.to) <= 0
  }
  return cmp(item.from, change.to) < 0 && cmp(change.from, item.to) < 0
}

function validateAgainstDoc(doc, items) {
  for (let i = 0; i < items.length; i++) {
    let item = items[i]
    if (!positionInBounds(doc, item.from) || !positionInBounds(doc, item.to))
      return REASON_BOUNDS
    if (doc.getRange(item.from, item.to) !== item.expected)
      return REASON_EXPECTED
  }
  return null
}

// Apply one whole batch inside a single operation so all of its items
// land as one undo record. Items are applied right-to-left so the
// coordinates of the earlier (left) edits stay valid. Returns the
// result plus the concrete change descriptors for queue rebasing.
function applyBatch(cm, doc, items) {
  let problem = validateAgainstDoc(doc, items)
  if (problem) return {status: "conflict", reason: problem}

  let changes = []
  runInOp(cm, () => {
    let ordered = items.map((item, index) => ({item, index}))
      .sort((a, b) => cmp(b.item.from, a.item.from) || cmp(b.item.to, a.item.to))
    for (let i = 0; i < ordered.length; i++) {
      let item = ordered[i].item
      let change = {
        from: copyPos(item.from),
        to: copyPos(item.to),
        text: doc.splitLines(item.text),
        origin: EXTERNAL_ORIGIN
      }
      makeChange(doc, change)
      changes.push(change)
    }
  })
  return {status: APPLIED, reason: APPLIED, changes}
}

function settle(batch, result) {
  if (batch.settled) return
  batch.settled = true
  batch.resolve(result)
}

// Map the items of a waiting batch through the changes of a batch that
// just landed. If any item's locating range was covered by that
// replacement, mark the batch blocked: it must conflict rather than
// being clipped/relocated by the document layer.
function rebaseThroughAppliedBatch(batch, changes) {
  for (let i = 0; i < batch.items.length; i++) {
    let item = batch.items[i]
    for (let j = 0; j < changes.length; j++) {
      let change = changes[j]
      if (itemCoveredByChange(item, change)) {
        batch.blockedReason = REASON_COVERED
        return
      }
      item.from = mapThroughChange(item.from, change)
      item.to = mapThroughChange(item.to, change)
    }
  }
}

// Drain all waiting batches in enqueue order. Each batch re-checks its
// expected text against the current document; a failure only settles
// that batch as conflict and the loop continues with the rest.
function drainQueue(cm) {
  let s = getState(cm)
  let batches = s.queue
  s.queue = []
  for (let i = 0; i < batches.length; i++) {
    let batch = batches[i]
    if (batch.settled) continue
    if (batch.doc !== cm.doc) {
      settle(batch, {status: "cancelled", reason: CANCELLED_SWAP})
      continue
    }
    if (batch.blockedReason) {
      settle(batch, {status: "conflict", reason: batch.blockedReason})
      continue
    }
    let result = applyBatch(cm, batch.doc, batch.items)
    if (result.status === APPLIED) {
      settle(batch, {status: APPLIED, reason: APPLIED})
      for (let j = i + 1; j < batches.length; j++) {
        let later = batches[j]
        if (!later.settled && !later.blockedReason)
          rebaseThroughAppliedBatch(later, result.changes)
      }
    } else {
      settle(batch, {status: "conflict", reason: result.reason})
    }
  }
}

// Revert the candidate currently in the old session's document and
// restore the selection to the position captured at compositionstart.
// Used by both Esc cancellation and swapDoc teardown.
function tearDownSession(cm, s) {
  let input = cm.display.input
  let composing = input && input.composing
  let session = s.session
  let doc = session ? session.doc : cm.doc

  let span = composing ? compositionSpan(composing, session) : null
  if (span && cmp(span.from, span.to) !== 0) {
    runInOp(cm, () => {
      makeChange(doc, {
        from: copyPos(span.from),
        to: copyPos(span.to),
        text: [""],
        origin: CANCEL_ORIGIN
      })
    })
  }
  if (session && session.start)
    cm.setCursor(session.start.line, session.start.ch)

  if (composing) {
    if (composing.range && typeof composing.range.clear === "function")
      composing.range.clear()
    input.composing = null
  }
  s.session = null
  // Drop the hidden textarea's candidate buffer so a late poll diff
  // cannot resurrect the cancelled text.
  if (input && typeof input.reset === "function") input.reset()
}

// --- Hooks used by the textarea input style and swapDoc -----------

export function noteCompositionStart(cm) {
  let s = getState(cm)
  let composing = cm.display.input.composing
  s.session = {
    doc: cm.doc,
    start: copyPos(composing && composing.start || cm.getCursor("from"))
  }
}

// Called from the compositionend handler after the final candidate
// input has been absorbed by the normal poll.
export function noteCompositionEnd(cm) {
  let s = getState(cm)
  if (!s.session) return
  s.session = null
  drainQueue(cm)
}

// Escape during an active composition cancels the candidate, restores
// the pre-composition text/selection and still drains the queue on the
// current document. Returns true when it handled an active session.
export function handleEscapeKey(cm) {
  let s = getState(cm)
  let input = cm.display.input
  if (!input || !input.composing || !s.session) return false
  tearDownSession(cm, s)
  drainQueue(cm)
  return true
}

// Called at the very start of CodeMirror.prototype.swapDoc (inside the
// swap operation). The old session's uncommitted candidate is
// discarded on the old Doc, its marker/listener state is cleared and
// every request still bound to that Doc is cancelled.
export function beforeSwapDoc(cm) {
  let s = states.get(cm)
  let input = cm.display.input
  let active = !!(input && input.composing)
  if (s && s.session) {
    tearDownSession(cm, s)
  } else if (active) {
    // Defensive path if the queue state was not tracking the session.
    let composing = input.composing
    if (composing.range && typeof composing.range.clear === "function")
      composing.range.clear()
    input.composing = null
    if (s) s.session = null
  }
  if (s) {
    for (let i = 0; i < s.queue.length; i++)
      settle(s.queue[i], {status: "cancelled", reason: CANCELLED_SWAP})
    s.queue = []
  }
}

// A composition-typed input event arriving while no composition
// session is live belongs to a stale/old session (for example after
// swapDoc). The normal textarea poll must not turn it into a document
// edit until the next compositionstart.
export function isStaleCompositionInput(cm, event) {
  let input = cm.display.input
  if (input && input.composing) return false
  return !!(event && (event.inputType === "insertCompositionText" ||
                     event.inputType === "insertFromComposition"))
}

// The public entry point. `this` is the CodeMirror instance.
export function queueExternalEdit(edits) {
  let cm = this
  let s = getState(cm)
  if (!Array.isArray(edits))
    return Promise.resolve({status: "conflict", reason: REASON_INVALID})

  let items = []
  for (let i = 0; i < edits.length; i++) {
    let item = normalizeItem(edits[i])
    if (item.error) return Promise.resolve({status: "conflict", reason: item.error})
    items.push(item)
  }
  if (batchesOverlap(items))
    return Promise.resolve({status: "conflict", reason: REASON_OVERLAP})

  let doc = cm.doc
  let boundsProblem = validateAgainstDoc(doc, items)
  if (boundsProblem)
    return Promise.resolve({status: "conflict", reason: boundsProblem})

  let input = cm.display && cm.display.input
  let composing = input && input.composing
  if (composing) {
    let span = compositionSpan(composing, s.session)
    if (span) {
      for (let i = 0; i < items.length; i++) {
        if (itemTouchesComposition(items[i], span))
          return Promise.resolve({status: "conflict", reason: REASON_COMPOSITION})
      }
    }
  }

  if (composing && s.session) {
    let batch = {
      id: ++s.batchSeq,
      doc: doc,
      items: items,
      settled: false,
      blockedReason: null,
      resolve: null
    }
    batch.promise = new Promise(resolve => { batch.resolve = resolve })
    s.queue.push(batch)
    return batch.promise
  }

  let result = applyBatch(cm, doc, items)
  return Promise.resolve({status: result.status, reason: result.reason})
}
