// Positional transforms for annotation endpoints.
//
// Endpoints are positions in a Trix Document: ordinary characters and
// attachments each count as one unit, and every block's terminating block
// break ("\n") counts too, so a position is an offset into the document's
// toString() rather than an index into rendered HTML.
//
// An endpoint additionally carries an insertion bias:
//
//   "before" - text inserted at the endpoint stays outside the range
//   "after"  - text inserted at the endpoint is absorbed into the range
//
// Transforms are derived purely from the numeric span of an edit. They never
// search the document for surrounding text, so identical words in different
// blocks cannot make an endpoint jump to the other occurrence.

import { normalizeRange, rangeIsCollapsed } from "../core/helpers/index.js"

export const INSERT_BEFORE = "before"
export const INSERT_AFTER = "after"

export const normalizeBias = (bias) => (bias === INSERT_AFTER ? INSERT_AFTER : INSERT_BEFORE)

// Apply an insertion of `length` units at collapsed range [position, position].
export function transformPositionForInsertion(position, bias, insertionPosition, length) {
  bias = normalizeBias(bias)
  if (length <= 0) return position
  if (insertionPosition < position) {
    return position + length
  }
  if (insertionPosition === position) {
    // Insertions strictly before the endpoint never absorb it; an "after"
    // endpoint absorbs text inserted at the same document position.
    return bias === INSERT_AFTER ? position + length : position
  }
  return position
}

// Apply a deletion over the half-open range [start, end].
//
// Returns the collapsed position the endpoint contracts to. A second return
// value flags a struck endpoint: the unit that owns the boundary was removed,
// which is what detaches an annotation whose two ends are both struck.
//
// Ownership follows the bias: a "before" boundary belongs to the unit on its
// right, an "after" boundary to the unit on its left. At the span edges only
// one of those units is removed, so bias decides the flag; strictly interior
// boundaries always lose their unit.
export function transformPositionForDeletion(position, bias, start, end) {
  if (end <= start) return [ position, false ]
  bias = normalizeBias(bias)
  const length = end - start

  if (position < start) {
    return [ position, false ]
  }
  if (position > end) {
    return [ position - length, false ]
  }
  if (position === start) {
    return [ start, bias === INSERT_BEFORE ]
  }
  if (position === end) {
    return [ start, bias === INSERT_AFTER ]
  }
  // start < position < end: the unit at the endpoint was removed, so the
  // endpoint contracts to the start of the deletion instead of silently
  // latching onto adjacent text.
  return [ start, true ]
}

// One concrete document edit, expressed as numeric spans.
//
//   { type: "insert", position, length }
//   { type: "delete", start, end }
//   { type: "move", start, end, insertPosition, insertedLength }
//
// A move is its own primitive. Decomposing it into a delete followed by an
// insert would collapse endpoints that sit inside the moved span before the
// units are reinserted, so they could not follow the text. Relocated units are
// never destroyed, hence a move never detaches an annotation.
//
// "delete" spans may themselves contain attachments: every document unit uses
// the same counting, so no special case is needed.
export function transformPosition(position, bias, change) {
  if (change.type === "insert") {
    return [ transformPositionForInsertion(position, bias, change.position, change.length), false ]
  }
  if (change.type === "delete") {
    return transformPositionForDeletion(position, bias, change.start, change.end)
  }
  if (change.type === "move") {
    return [ transformPositionForMove(position, bias, change), false ]
  }
  return [ position, false ]
}

// Boundary mapping for moving [start, end) to `insertPosition`, the latter
// expressed on the post-removal axis (the value Document's own move arithmetic
// lands on). A pure move permutes the same units and destroys none, so it never
// detaches. A boundary sits between a left and a right unit; bias names which
// unit the boundary follows when the move splits them at a span edge.
export function transformPositionForMove(position, bias, { start, end, insertPosition }) {
  bias = normalizeBias(bias)
  const length = end - start

  // Candidate obtained by following the unit to the boundary's right.
  const rightMoved = start <= position && position < end
  let rightResult
  if (rightMoved) {
    rightResult = insertPosition + (position - start)
  } else {
    const afterRemoval = position >= end ? position - length : position
    rightResult = afterRemoval >= insertPosition ? afterRemoval + length : afterRemoval
  }

  // Candidate obtained by following the unit to the boundary's left.
  const leftMoved = start < position && position <= end
  let leftResult
  if (leftMoved) {
    leftResult = insertPosition + (position - start)
  } else {
    const leftIndex = position - 1
    const afterRemoval = leftIndex >= end ? leftIndex - length : leftIndex
    leftResult = afterRemoval >= insertPosition ? afterRemoval + 1 + length : afterRemoval + 1
  }

  return bias === INSERT_AFTER ? leftResult : rightResult
}

// Transform a full annotation against a sequence of changes. Returns a plain
// record; the caller owns persistence and identity.
//
//   { start, end, startBias, endBias, detached }
//
// A half-open range whose two endpoints are both covered by deletions keeps
// every positional/bias field but is marked detached: it must never quietly
// point at the text next to the deletion. Endpoints merely contracted to a
// shared deletion boundary (e.g. [2,4] deleting [3,5]) stay attached and
// become a collapsed range at that boundary.
export function transformAnnotation(annotation, changes) {
  let { start, end, startBias, endBias } = annotation
  let startStruck = false
  let endStruck = false

  for (const change of normalizeChanges(changes)) {
    let startResult, endResult
    ;[ start, startResult ] = transformPosition(start, startBias, change)
    ;[ end, endResult ] = transformPosition(end, endBias, change)
    startStruck = startStruck || startResult
    endStruck = endStruck || endResult
  }

  const detached = !!annotation.detached || (startStruck && endStruck)
  if (end < start) end = start

  return { start, end, startBias: normalizeBias(startBias), endBias: normalizeBias(endBias), detached }
}

// Normalize an arbitrary edit between two documents into ordered delete/insert
// changes. Replacements and moves arrive as separate spans, so no text is ever
// located by its string value.
export function normalizeChanges(changes = []) {
  return changes
    .map((change) => {
      if (change.type === "insert") {
        const position = change.position ?? 0
        const length = change.length ?? 0
        return length > 0 ? { type: "insert", position, length } : null
      }
      if (change.type === "delete") {
        const range = normalizeRange([ change.start, change.end ])
        return rangeIsCollapsed(range) ? null : { type: "delete", start: range[0], end: range[1] }
      }
      if (change.type === "move") {
        const range = normalizeRange([ change.start, change.end ])
        if (rangeIsCollapsed(range)) return null
        return {
          type: "move",
          start: range[0],
          end: range[1],
          insertPosition: change.insertPosition ?? 0,
          insertedLength: change.insertedLength ?? range[1] - range[0],
        }
      }
      return null
    })
    .filter(Boolean)
}

export default {
  INSERT_BEFORE,
  INSERT_AFTER,
  normalizeBias,
  transformPosition,
  transformPositionForInsertion,
  transformPositionForDeletion,
  transformPositionForMove,
  transformAnnotation,
  normalizeChanges,
}
