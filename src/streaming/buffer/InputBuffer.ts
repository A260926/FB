export interface InputBuffer {
  push: (chunk: string) => void
  flush: (position: number) => void
  charAt: (index: number) => string
  charCodeAt: (index: number) => number
  substring: (start: number, end: number) => string
  length: () => number
  currentLength: () => number
  currentBufferSize: () => number
  offset: () => number
  isClosed: () => boolean
  isEnd: (index: number) => boolean
  close: () => void
}

const indexOutOfRangeMessage = 'Index out of range, please configure a larger buffer size'

/**
 * Moving-window input buffer.
 *
 * The parser addresses the input by a global index that keeps increasing
 * across chunks, while flushed prefixes are removed via flush(). The previous
 * implementation accumulated every chunk into one string with `+=` and
 * truncated it with substring(); when chunks arrive a few characters at a
 * time (SSE deltas), this builds a deep rope of concatenated/sliced strings
 * and every sequential charAt() becomes expensive (the CPU cliff seen with
 * long fields fed one tiny delta at a time).
 *
 * Here the retained window is stored as an array of segments (the pushed
 * chunks, with a boundary split when flush() cuts through a segment). Lookup
 * uses a cursor cache for the parser's dominant forward-sequential scan and
 * falls back to a binary search for random access. Flush drops whole segments
 * in O(number of dropped segments) and only slices the one boundary segment.
 */
export function createInputBuffer(): InputBuffer {
  let segments: string[] = []
  let segmentStarts: number[] = [] // global index of segments[i]'s first char
  let currentLength = 0
  let closed = false

  // Hint cursor for sequential reads: the last located index/segment.
  let cursorIndex = -1
  let cursorSegment = 0

  function offset(): number {
    return segmentStarts.length > 0 ? segmentStarts[0] : 0
  }

  function ensure(index: number) {
    const base = offset()

    if (index < base) {
      throw new Error(`${indexOutOfRangeMessage} (index: ${index}, offset: ${base})`)
    }

    if (index >= currentLength) {
      if (!closed) {
        throw new Error(`${indexOutOfRangeMessage} (index: ${index})`)
      }
    }
  }

  function push(chunk: string) {
    if (chunk.length === 0) {
      return
    }

    segmentStarts.push(currentLength)
    segments.push(chunk)
    currentLength += chunk.length
  }

  /**
   * Locate the segment containing global `index`. Returns the segment index
   * and the index local to that segment. Maintains the sequential-read cursor.
   */
  function locate(index: number): { segment: number; local: number } {
    // Fast path: the parser scans forward one character at a time.
    if (cursorIndex >= 0 && index === cursorIndex + 1 && cursorSegment < segments.length) {
      const segStart = segmentStarts[cursorSegment]
      const segEnd = segStart + segments[cursorSegment].length

      if (index < segEnd) {
        cursorIndex = index
        return { segment: cursorSegment, local: index - segStart }
      }

      if (index === segEnd && cursorSegment + 1 < segments.length) {
        cursorSegment++
        cursorIndex = index
        return { segment: cursorSegment, local: 0 }
      }
    }

    // Binary search for the last segment whose start is <= index.
    let lo = 0
    let hi = segments.length - 1
    while (lo < hi) {
      const mid = (lo + hi + 1) >> 1
      if (segmentStarts[mid] <= index) {
        lo = mid
      } else {
        hi = mid - 1
      }
    }

    cursorSegment = lo
    cursorIndex = index
    return { segment: lo, local: index - segmentStarts[lo] }
  }

  function flush(position: number) {
    if (position > currentLength || segments.length === 0) {
      return
    }

    const base = offset()
    if (position <= base) {
      return
    }

    const { segment: boundary, local } = locate(position)
    const nextSegments: string[] = []
    const nextStarts: number[] = []

    if (local > 0) {
      // The flush boundary cuts through `boundary`; keep its tail.
      nextSegments.push(segments[boundary].slice(local))
      nextStarts.push(position)
    } else {
      // The boundary is exactly at the start of `boundary`.
      nextSegments.push(segments[boundary])
      nextStarts.push(segmentStarts[boundary])
    }

    for (let s = boundary + 1; s < segments.length; s++) {
      nextSegments.push(segments[s])
      nextStarts.push(segmentStarts[s])
    }

    segments = nextSegments
    segmentStarts = nextStarts
    cursorIndex = -1
    cursorSegment = 0
  }

  function charAt(index: number): string {
    ensure(index)

    if (index >= currentLength) {
      // Closed input allows reads at/past the end; mirror the old buffer's
      // String.charAt behavior (returns '').
      return ''
    }

    // Fast path for the common case of a single flat segment (one large
    // write, or the consolidated window after a flush): no lookup object.
    if (segments.length === 1) {
      return segments[0].charAt(index - segmentStarts[0])
    }

    const { segment, local } = locate(index)
    return segments[segment].charAt(local)
  }

  function charCodeAt(index: number): number {
    ensure(index)

    if (index >= currentLength) {
      return NaN
    }

    if (segments.length === 1) {
      return segments[0].charCodeAt(index - segmentStarts[0])
    }

    const { segment, local } = locate(index)
    return segments[segment].charCodeAt(local)
  }

  function substring(start: number, end: number): string {
    ensure(end - 1) // -1 because end is excluded
    ensure(start)

    if (end <= start || segments.length === 0) {
      return ''
    }

    if (segments.length === 1) {
      return segments[0].slice(start - segmentStarts[0], end - segmentStarts[0])
    }

    const atStart = locate(start)
    const atEnd = locate(end - 1)

    if (atStart.segment === atEnd.segment) {
      return segments[atStart.segment].slice(atStart.local, atEnd.local + 1)
    }

    const parts: string[] = [segments[atStart.segment].slice(atStart.local)]
    for (let s = atStart.segment + 1; s < atEnd.segment; s++) {
      parts.push(segments[s])
    }
    parts.push(segments[atEnd.segment].slice(0, atEnd.local + 1))
    return parts.join('')
  }

  function length(): number {
    if (!closed) {
      throw new Error('Cannot get length: input is not yet closed')
    }

    return currentLength
  }

  function isEnd(index: number): boolean {
    if (!closed) {
      ensure(index)
    }

    return index >= currentLength
  }

  function close() {
    closed = true
  }

  return {
    push,
    flush,
    charAt,
    charCodeAt,
    substring,
    length,
    currentLength: () => currentLength,
    currentBufferSize: () => currentLength - offset(),
    offset,
    isClosed: () => closed,
    isEnd,
    close
  }
}
