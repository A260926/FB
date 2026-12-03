// Numeric change descriptors for the document operations Composition performs.
//
// Every descriptor speaks only in document positions and lengths (characters,
// attachments and block breaks each count as one unit). The surrounding text
// is never read or searched, which is what keeps an endpoint anchored when the
// same word appears in two different blocks.
//
// The descriptors mirror Document's own arithmetic by replaying the same
// operations on throwaway document copies, so quirks such as the empty-block
// replacement and the block-break position shift stay in lockstep.

import { normalizeRange, rangeIsCollapsed } from "../core/helpers/index.js"

// Replacing a selection with inserted text: the selection is removed first,
// then the new content lands at the selection start.
export function changesForReplacement(range, insertedLength) {
  const [ start, end ] = normalizeRange(range)
  const changes = []
  if (end > start) {
    changes.push({ type: "delete", start, end })
  }
  if (insertedLength > 0) {
    changes.push({ type: "insert", position: start, length: insertedLength })
  }
  return changes
}

export function changesForInsertion(position, length) {
  return length > 0 ? [ { type: "insert", position, length } ] : []
}

export function changesForDeletion(range) {
  const [ start, end ] = normalizeRange(range)
  return end > start ? [ { type: "delete", start, end } ] : []
}

// Mirror of Document#removeTextAtRange. Usually the nominal range is the
// deleted span, but the single-character block-boundary case removes a line
// break inside the following block instead. Endpoints must follow the unit
// that actually disappears.
export function changesForDocumentDeletion(document, range) {
  range = normalizeRange(range)
  const [ leftPosition, rightPosition ] = range
  if (rangeIsCollapsed(range)) return []

  const [ leftLocation, rightLocation ] = Array.from(document.locationRangeFromRange(range))
  const leftBlock = document.getBlockAtIndex(leftLocation.index)
  const rightBlock = document.getBlockAtIndex(rightLocation.index)

  const removeRightNewline =
    rightPosition - leftPosition === 1 &&
    leftBlock.getBlockBreakPosition() === leftLocation.offset &&
    rightBlock.getBlockBreakPosition() !== rightLocation.offset &&
    rightBlock.text.getStringAtPosition(rightLocation.offset) === "\n"

  if (removeRightNewline) {
    const actualStart = document.positionFromLocation({
      index: rightLocation.index,
      offset: rightLocation.offset,
    })
    return [ { type: "delete", start: actualStart, end: actualStart + 1 } ]
  }

  return [ { type: "delete", start: leftPosition, end: rightPosition } ]
}

// Operations whose exact inserted length is awkward to predict (document
// merges, formatted block breaks) reduce to "remove the selection, then insert
// enough units at its start to account for the new document length". The span
// math still depends only on positions and lengths, never on text content.
export function changesForNetReplacement(oldDocument, newDocument, range) {
  const [ start, end ] = normalizeRange(range)
  const removedLength = end - start
  const insertedLength = removedLength + (newDocument.getLength() - oldDocument.getLength())
  return changesForReplacement(range, Math.max(0, insertedLength))
}

// Mirror of Document#insertDocumentAtRange, expressed as change spans. The
// exact inserted unit count is read back from the real result so that block
// splitting (which introduces a fresh block break at the split point) stays in
// lockstep; only positions are derived here.
export function changesForDocumentInsertion(document, insertedDocument, range) {
  range = normalizeRange(range)
  const [ position ] = range
  const { offset } = document.locationFromPosition(position)
  const block = document.getBlockAtPosition(position)
  const length = insertedDocument.getLength()

  if (rangeIsCollapsed(range) && block.isEmpty() && !block.hasAttributes()) {
    // The empty block (its block break is the only unit) is removed first.
    return [
      { type: "delete", start: position, end: position + 1 },
      { type: "insert", position, length },
    ]
  }

  // Read the real net unit delta: a mid-block split adds one block break that
  // is not part of the inserted document.
  const resultLength = document.insertDocumentAtRange(insertedDocument, range).getLength()
  const insertedCount = Math.max(0, resultLength - document.getLength() + (range[1] - range[0]))

  let insertPosition = position
  if (rangeIsCollapsed(range) && block.getBlockBreakPosition() === offset) {
    // Document inserts after the block break in this case.
    insertPosition = position + 1
  }
  return changesForReplacement(range, 0).concat(
    insertedCount > 0 ? [ { type: "insert", position: insertPosition, length: insertedCount } ] : []
  )
}

// Mirror of Document#moveTextFromRangeToPosition. A drag relocates units
// without destroying them, so it is described as one "move" change: the
// endpoint transform keeps interior boundaries attached to the moved text
// instead of collapsing through a synthetic delete/insert pair.
//
// The single-block case (the normal text drag) relocates exactly the selected
// units to the same post-removal slot Document computes. Multi-block drags fall
// back to explicit delete/insert spans, which are still purely positional.
export function changesForMove(document, range, destination) {
  range = normalizeRange(range)
  const [ start, end ] = range
  if (start <= destination && destination <= end) return []

  const movedDocument = document.getDocumentAtRange(range)
  const movedLength = movedDocument.getLength()
  const movingRightward = start < destination
  const blocks = movedDocument.getBlocks()

  let insertPosition = movingRightward ? destination - movedLength : destination

  if (blocks.length === 1) {
    const textLength = blocks[0].getTextWithoutBlockBreak().getLength()
    if (movingRightward) insertPosition += 1
    if (textLength === 0) return []
    return [ { type: "move", start, end, insertPosition, insertedLength: textLength } ]
  }

  // Multi-block: Document reinserts the leading block and the remaining blocks
  // in two steps. Describe them as explicit spans; no string lookup occurs.
  const changes = [ { type: "delete", start, end } ]
  let result = document.removeTextAtRange(range)
  const firstText = blocks[0].text
  const firstLength = firstText.getLength()
  changes.push({ type: "insert", position: insertPosition, length: firstLength })
  result = result.insertTextAtRange(firstText, insertPosition)

  let restPosition = insertPosition + firstLength
  const restDocument = new document.constructor(blocks.slice(1))
  const restRange = normalizeRange(restPosition)
  const restBlock = result.getBlockAtPosition(restPosition)
  const restLocation = result.locationFromPosition(restPosition)
  if (rangeIsCollapsed(restRange) && restBlock.isEmpty() && !restBlock.hasAttributes()) {
    changes.push({ type: "delete", start: restPosition, end: restPosition + 1 })
  } else if (rangeIsCollapsed(restRange) && restBlock.getBlockBreakPosition() === restLocation.offset) {
    restPosition += 1
  }
  const restLength = restDocument.getLength()
  if (restLength > 0) {
    changes.push({ type: "insert", position: restPosition, length: restLength })
  }
  return changes
}
