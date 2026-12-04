import {placeholderChar as defaultPlaceholderChar} from './constants.js'
import {isString} from './utilities.js'

// Text Mask's default mode works in UTF-16 code units. `characterMode: 'grapheme'`
// instead treats every mask slot as one extended grapheme cluster (for example
// a precomposed or decomposed accented letter, a ZWJ emoji sequence such as
// `👩🏽‍💻`, or a regional-indicator flag such as `🇨🇳`).
//
// Segmentation is provided by the platform `Intl.Segmenter` API with
// `granularity: 'grapheme'`. Runtime requirement: Intl.Segmenter must be
// available (Chrome/Edge 87+, Firefox 70+, Safari 14.1+, Node.js 16+).
// The cluster substrings are sliced verbatim from the input: Text Mask never
// normalizes text (no NFC/NFD conversion) and never splits a cluster apart and
// rebuilds it.
let cachedSegmenter

export function isGraphemeCharacterMode(characterMode) {
  return characterMode === 'grapheme'
}

export function assertGraphemeSupport() {
  if (typeof Intl === 'undefined' || typeof Intl.Segmenter !== 'function') {
    throw new Error(
      'Text-mask: characterMode "grapheme" requires the platform Intl.Segmenter API ' +
      '(Intl.Segmenter with granularity "grapheme"). It is supported by modern browsers ' +
      '(Chrome/Edge 87+, Firefox 70+, Safari 14.1+) and Node.js 16 or later. ' +
      'Please run in a platform that provides it, or omit characterMode to use the ' +
      'default UTF-16 code-unit behavior.'
    )
  }
}

export function getGraphemeSegmenter() {
  assertGraphemeSupport()

  if (!cachedSegmenter) {
    cachedSegmenter = new Intl.Segmenter(undefined, {granularity: 'grapheme'})
  }

  return cachedSegmenter
}

// Returns the extended grapheme clusters of `value` as exact substrings.
export function splitGraphemes(value) {
  if (!isString(value) || value === '') {
    return []
  }

  const segmenter = getGraphemeSegmenter()
  const clusters = []

  for (const segment of segmenter.segment(value)) {
    clusters.push(segment.segment)
  }

  return clusters
}

// Returns one entry per cluster: `{cluster, start, end}` where `start` and
// `end` are UTF-16 code-unit offsets into `value` (`end` is exclusive).
export function graphemeLayout(value) {
  if (!isString(value) || value === '') {
    return []
  }

  const segmenter = getGraphemeSegmenter()
  const layout = []

  for (const segment of segmenter.segment(value)) {
    layout.push({
      cluster: segment.segment,
      start: segment.index,
      end: segment.index + segment.segment.length
    })
  }

  return layout
}

// Converts a UTF-16 caret offset (the coordinate used by the DOM selection,
// the dynamic mask callback's `currentCaretPosition`, pipe indexes and the
// adjusted caret returned to the input) into cluster coordinates.
//
// Returns `{position, containing}`:
//   * `position` is the cluster-coordinate caret position, i.e. the number of
//     clusters before the boundary the offset points at (the cluster-space
//     analog of a UTF-16 `selectionEnd`).
//   * `containing` is the index of the cluster that the offset falls strictly
//     inside, or `-1` when the offset is on a cluster boundary.
//
// Offsets are clamped to the string length, matching DOM selection behavior.
export function utf16OffsetToClusterPosition(value, offset) {
  const layout = graphemeLayout(value)

  if (layout.length === 0) {
    return {position: 0, containing: -1}
  }

  let utf16Offset = Number.isFinite(offset) ? Number(offset) : value.length
  utf16Offset = Math.max(0, Math.min(utf16Offset, value.length))

  for (let clusterIndex = 0; clusterIndex < layout.length; clusterIndex += 1) {
    const cluster = layout[clusterIndex]

    if (utf16Offset >= cluster.end) {
      // The caret is at or past the end of this cluster; keep scanning.
      continue
    }

    // utf16Offset < cluster.end: the offset is at the cluster start or inside it.
    if (utf16Offset > cluster.start) {
      return {position: clusterIndex, containing: clusterIndex}
    }

    // The offset is exactly at the start of this cluster (a boundary).
    return {position: clusterIndex, containing: -1}
  }

  // The offset is at the end of the whole string.
  return {position: layout.length, containing: -1}
}

// Maps a cluster-coordinate boundary position (0..clusterCount) back to a UTF-16
// offset in `value`. The result always sits on a cluster boundary, so a caret
// placed there can never land inside a surrogate pair, combining sequence or
// ZWJ sequence.
export function clusterPositionToUtf16Offset(value, clusterPosition) {
  const layout = graphemeLayout(value)

  if (layout.length === 0) {
    return 0
  }

  const position = Math.max(0, Math.min(Number(clusterPosition) || 0, layout.length))

  if (position === 0) {
    return 0
  }

  if (position >= layout.length) {
    return value.length
  }

  return layout[position].start
}

// Snaps an arbitrary UTF-16 caret offset to the nearest cluster boundary at or
// before it (the start edge of the intersecting cluster when the offset falls
// inside one). Used as a final guarantee before writing `selectionRange` in
// grapheme mode.
export function snapUtf16CaretToClusterBoundary(value, utf16Offset) {
  const {position} = utf16OffsetToClusterPosition(value, utf16Offset)
  return clusterPositionToUtf16Offset(value, position)
}

// Validates the grapheme-mode configuration. Every mask slot must be either a
// regular expression (which receives one complete cluster) or a string literal
// containing exactly one extended grapheme cluster, and `placeholderChar` must
// be exactly one cluster. Throws a descriptive error before the input element
// is ever rewritten.
export function validateGraphemeMask(mask, placeholderChar = defaultPlaceholderChar) {
  assertGraphemeSupport()

  if (!Array.isArray(mask)) {
    throw new Error(
      'Text-mask: characterMode "grapheme" requires the mask property to be an array ' +
      'of RegExp slots or single-cluster string literals.'
    )
  }

  if (!isString(placeholderChar)) {
    throw new Error(
      'Text-mask: characterMode "grapheme" requires `placeholderChar` to be a string ' +
      `containing exactly one extended grapheme cluster; received ${JSON.stringify(placeholderChar)}.`
    )
  }

  const placeholderClusters = splitGraphemes(placeholderChar)

  if (placeholderClusters.length !== 1) {
    throw new Error(
      'Text-mask: characterMode "grapheme" requires `placeholderChar` to be exactly one ' +
      'extended grapheme cluster (a single accented letter, emoji or other cluster; ' +
      'it must not contain several clusters). The placeholder character received is ' +
      `${JSON.stringify(placeholderChar)}, which segments into ${placeholderClusters.length} ` +
      `cluster(s): ${JSON.stringify(placeholderClusters)}.`
    )
  }

  for (let slotIndex = 0; slotIndex < mask.length; slotIndex += 1) {
    const slot = mask[slotIndex]

    if (slot instanceof RegExp) {
      continue
    }

    if (!isString(slot)) {
      throw new Error(
        'Text-mask: characterMode "grapheme" mask slot at index ' + slotIndex +
        ' must be a RegExp or a string literal of exactly one extended grapheme ' +
        `cluster; received ${JSON.stringify(slot)}.`
      )
    }

    const literalClusters = splitGraphemes(slot)

    if (literalClusters.length !== 1) {
      throw new Error(
        'Text-mask: characterMode "grapheme" requires every string literal in the mask ' +
        'to be exactly one extended grapheme cluster (mask caret traps `[]` must be ' +
        'returned by a mask function and are processed before validation). Mask literal ' +
        `at index ${slotIndex} is ${JSON.stringify(slot)}, which segments into ` +
        `${literalClusters.length} cluster(s): ${JSON.stringify(literalClusters)}.`
      )
    }
  }
}
