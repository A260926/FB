/**
 * EventSource/Server-Sent Events parser
 * @see https://html.spec.whatwg.org/multipage/server-sent-events.html
 */
import {ParseError} from './errors.ts'
import type {EventSourceParser, ParserConfig} from './types.ts'

// ASCII codes used in the hot parsing paths.
const LF = 10
const SPACE = 32
const MAX_FIELD_PREFIX_LENGTH = 6

// Returned by the line scanners when processing stopped because the parser was
// terminated (max buffer size overflow). The remainder of the current input is
// discarded, matching the previous `processLines` returning an empty trailing line.
const SCAN_ABORTED = -1

// Returned by `resumeAfterSkip` when no terminator appears in the current chunk,
// so the discarded line is still in progress across the feed boundary.
const SKIP_WAITING = -1

/**
 * Creates a new EventSource parser.
 *
 * @param config - Parser configuration. Accepts callbacks (see {@link ParserCallbacks})
 *   and options like `maxBufferSize` (see {@link ParserConfig}).
 *
 * @returns A new EventSource parser, with `feed` and `reset` methods.
 * @public
 */
export function createParser(config: ParserConfig): EventSourceParser {
  if (typeof config === 'function') {
    throw new TypeError(
      '`config` must be an object, got a function instead. Did you mean `createParser({onEvent: fn})`?',
    )
  }

  const {maxBufferSize, onComment, onError, onEvent, onId, onRetry} = config

  // Trailing bytes from prior `feed()` calls that did not yet form a complete line.
  // Stored as an array of fragments and only joined when a line terminator arrives.
  // Concatenating per-feed (`prefix + chunk`) is O(N²) when a single SSE line spans
  // many chunks (e.g. a large `data:` payload streamed in tiny slices, or an MCP-style
  // server that emits one giant content block). Buffering as fragments + joining once
  // makes the same workload linear.
  const pendingFragments: string[] = []

  // Running total of `pendingFragments` lengths, kept in sync with the array so the
  // `maxBufferSize` check doesn't have to walk the fragment list on every feed.
  let pendingFragmentsLength = 0

  // Empty or partial leading BOM; undefined once the BOM check is complete.
  let bomPrefix: string | undefined = ''
  let id: string | undefined
  let data = ''
  let dataLines = 0
  let eventType: string | undefined

  // Set after a `maxBufferSize` overflow. Once tripped, `feed()` throws until
  // `reset()` is called — see the comment on `maxBufferSize` in `ParserConfig`.
  let terminated = false
  let skippingLine = false

  // The previous `feed()` ended on a bare CR. A LF arriving as the first character
  // of the next chunk is the second half of a CRLF pair and must be swallowed rather
  // than treated as a blank line; any other character confirms the CR was a complete
  // terminator. This is the state that makes re-chunked CRLF/CR streams parse
  // identically to a single whole-stream feed.
  let pendingCR = false

  /**
   * Feeds a chunk of the SSE stream to the parser. Any trailing bytes that do
   * not yet form a complete line are held back and prepended to the next chunk,
   * so callers can pass arbitrary slices of the stream without worrying about
   * line boundaries.
   *
   * Line terminators (`\n`, `\r` and `\r\n`, including mixed and split forms) are
   * recognized inline while scanning, so splitting a CRLF pair across two chunks
   * never produces a phantom blank line.
   *
   * Per the SSE spec, one leading UTF-8 BOM is stripped before parsing,
   * even when split across chunks. This handles both the raw 3-byte form (0xEF 0xBB
   * 0xBF) and a single decoded U+FEFF, so a leading BOM is ignored regardless of
   * how the caller decoded the bytes.
   *
   * @see https://html.spec.whatwg.org/multipage/server-sent-events.html#parsing-an-event-stream
   */
  function feed(chunk: string) {
    if (terminated) {
      throw new Error(
        'Cannot feed parser: it was terminated after exceeding the configured max buffer size. Call `reset()` to resume parsing.',
      )
    }

    if (bomPrefix !== undefined) {
      chunk = bomPrefix + chunk
      // Wait only while the input could still be a raw BOM. Empty chunks must
      // not finish the check, and a mismatched prefix must remain ordinary input.
      if (chunk === '' || chunk === '\xEF' || chunk === '\xEF\xBB') {
        bomPrefix = chunk
        return
      }
      bomPrefix = undefined
      // Strip exactly one leading BOM, in decoded or raw byte-valued form.
      chunk = chunk.replace(/^(?:\uFEFF|\xEF\xBB\xBF)/, '')
    }

    if (chunk === '') {
      return
    }

    // Offset of the first unconsumed character in `chunk`; non-zero only when a
    // bare CR ending the previous feed claims a leading LF as its CRLF second half.
    let start = 0

    if (pendingCR) {
      pendingCR = false
      if (chunk.charCodeAt(0) === LF) {
        start = 1
        if (start >= chunk.length) {
          return
        }
      }
    }

    // Rare resume state from a prior chunk boundary: a line being discarded. The
    // actual handling lives out-of-line in `resumeAfterSkip`.
    if (skippingLine) {
      const resume = resumeAfterSkip(chunk, start)
      if (resume === SKIP_WAITING) {
        return
      }
      start = resume
      if (start >= chunk.length) {
        return
      }
    }

    // Everything below works on `body`, the chunk with any boundary characters
    // (a CRLF's swallowed LF, a discarded line's terminator) removed. A buffered
    // partial line and a pending CR are mutually exclusive, so when fragments
    // exist `start` is always 0 and `body === chunk` — the slice is only taken
    // in the rare split-terminator cases.
    const body = start === 0 ? chunk : chunk.slice(start)

    if (pendingFragments.length > 0) {
      // A partial line is already buffered across feed boundaries. If this chunk
      // adds no terminator, append it as another fragment without concatenating —
      // that's the O(N²) trap we're avoiding (a large single `data:` payload split
      // across many tiny chunks). Once a terminator arrives, join everything once.
      if (body.indexOf('\n') === -1 && body.indexOf('\r') === -1) {
        if (pendingFragmentsLength < MAX_FIELD_PREFIX_LENGTH) {
          const head =
            pendingFragments.join('') +
            body.slice(0, MAX_FIELD_PREFIX_LENGTH - pendingFragmentsLength)
          if (!shouldBufferTrailing(head)) {
            pendingFragments.length = 0
            pendingFragmentsLength = 0
            skippingLine = true
            return
          }
        }
        pendingFragments.push(body)
        pendingFragmentsLength += body.length
        checkForBufferOverflow()
        return
      }

      const joined = joinFragments(body)
      const end = body.indexOf('\r') === -1 ? scanLF(joined, 0) : scanMixed(joined, 0)
      if (end === SCAN_ABORTED) {
        return
      }
      storeTrailing(joined.slice(end))
      checkForBufferOverflow()
      return
    }

    // Hot path: no buffered prefix. Scan the chunk directly. The only whole-chunk
    // probe is the CR test that selects the scanner, matching the cost of the
    // previous implementation's per-chunk CR check — a LF-only stream pays for a
    // single `indexOf('\r')` and otherwise runs the same line loop as before.
    const end = body.indexOf('\r') === -1 ? scanLF(body, 0) : scanMixed(body, 0)
    if (end === SCAN_ABORTED) {
      return
    }

    storeTrailing(body.slice(end))
    checkForBufferOverflow()
  }

  function joinFragments(chunk: string): string {
    pendingFragments.push(chunk)
    const input = pendingFragments.join('')
    pendingFragments.length = 0
    pendingFragmentsLength = 0
    return input
  }

  // Out-of-line handler for the rare post-boundary state: we are discarding an
  // invalid line until its terminator arrives. Returns the index at which normal
  // parsing resumes in `chunk`, or SKIP_WAITING when the whole chunk is consumed.
  function resumeAfterSkip(chunk: string, start: number): number {
    const lf = chunk.indexOf('\n', start)
    const cr = chunk.indexOf('\r', start)
    if (lf === -1 && cr === -1) {
      return SKIP_WAITING
    }

    skippingLine = false

    if (cr === -1 || (lf !== -1 && lf < cr)) {
      return lf + 1
    }

    // CR terminator. If it is the last character, the LF half of a possible CRLF
    // pair arrives in the next feed — arm `pendingCR` and wait.
    if (cr + 1 >= chunk.length) {
      pendingCR = true
      return SKIP_WAITING
    }

    const resume = cr + 1
    return chunk.charCodeAt(resume) === LF ? resume + 1 : resume
  }

  function storeTrailing(trailing: string) {
    if (!trailing) return

    if (shouldBufferTrailing(trailing)) {
      pendingFragments.push(trailing)
      pendingFragmentsLength = trailing.length
      return
    }

    skippingLine = true
  }

  function shouldBufferTrailing(trailing: string) {
    const firstCharCode = trailing.charCodeAt(0)
    return (
      (firstCharCode === 58 && !!onComment) ||
      (firstCharCode === 100 && isPotentialField(trailing, 'data')) ||
      (firstCharCode === 101 && isPotentialField(trailing, 'event')) ||
      (firstCharCode === 105 && isPotentialField(trailing, 'id')) ||
      (firstCharCode === 114 && isPotentialField(trailing, 'retry'))
    )
  }

  // Returns true when parsing must stop for the current chunk (the parser was already
  // terminated or has just overflowed), and false when processing can continue.
  function checkForBufferOverflow() {
    if (terminated) return true
    if (maxBufferSize === undefined) return false
    if (pendingFragmentsLength + data.length <= maxBufferSize) return false

    terminated = true
    pendingFragments.length = 0
    pendingFragmentsLength = 0
    id = undefined
    data = ''
    dataLines = 0
    eventType = undefined
    skippingLine = false
    pendingCR = false
    onError?.(
      new ParseError(`Buffered data exceeded max buffer size of ${maxBufferSize} characters`, {
        type: 'max-buffer-size-exceeded',
      }),
    )
    return true
  }

  /**
   * Line scanner for input containing no CR characters — every terminator is a LF.
   * This is the hot path for LF-only streams and is kept branch-light: one
   * `indexOf('\n')` per line, with blank-line and single-line `data:` events
   * inlined. Returns the index of any trailing partial line, or SCAN_ABORTED when
   * a buffer overflow terminated parsing mid-chunk.
   */
  function scanLF(chunk: string, start: number): number {
    let searchIndex = start

    let lfIndex = chunk.indexOf('\n', searchIndex)
    while (lfIndex !== -1) {
      // Blank line: end-of-event marker. Dispatch the accumulated event (if any)
      // and reset the buffered fields. This is hoisted out of `processLineAt` because
      // it's the single most common line shape after `data:` lines.
      if (searchIndex === lfIndex) {
        dispatchEvent()
        searchIndex = lfIndex + 1
        lfIndex = chunk.indexOf('\n', searchIndex)
        continue
      }
      const firstCharCode = chunk.charCodeAt(searchIndex)
      if (isDataPrefix(chunk, searchIndex, firstCharCode)) {
        // `data:` line — append the value to the event's data buffer.
        // 'data:'.length === 5, 'data: '.length === 6
        const valueStart =
          chunk.charCodeAt(searchIndex + 5) === SPACE ? searchIndex + 6 : searchIndex + 5
        const value = chunk.slice(valueStart, lfIndex)
        // Fast path within a fast path: if this is the first data line AND the
        // next char is another LF (i.e. `data:foo\n\n`), dispatch immediately
        // without ever writing to the `data` buffer. This is the shape of a
        // typical single-line SSE event (ChatGPT-style streams, etc.) and is
        // hot enough to be worth the duplication.
        if (dataLines === 0 && chunk.charCodeAt(lfIndex + 1) === LF) {
          if (id !== undefined) {
            onId?.(id)
          }
          onEvent?.({id, event: eventType, data: value})
          id = undefined
          data = ''
          eventType = undefined
          searchIndex = lfIndex + 2
          lfIndex = chunk.indexOf('\n', searchIndex)
          continue
        }
        // Multi-line data: concatenate with newline separator per spec.
        data = dataLines === 0 ? value : `${data}\n${value}`
        dataLines++
      } else if (isEventPrefix(chunk, searchIndex, firstCharCode)) {
        // `event:` line — set the event type for the next dispatch. Per spec,
        // an empty value resets `event type` to its default (undefined here).
        // 'event:'.length === 6, 'event: '.length === 7
        eventType =
          chunk.slice(
            chunk.charCodeAt(searchIndex + 6) === SPACE ? searchIndex + 7 : searchIndex + 6,
            lfIndex,
          ) || undefined
      } else {
        // Everything else: `id:`, `retry:`, comment lines (`:` prefix), unknown
        // fields, or malformed lines. These are rarer and go through the full
        // per-line parser, which handles the SSE field grammar in detail.
        parseLine(chunk, searchIndex, lfIndex)
      }
      if (checkForBufferOverflow()) return SCAN_ABORTED
      searchIndex = lfIndex + 1
      lfIndex = chunk.indexOf('\n', searchIndex)
    }
    return searchIndex
  }

  /**
   * Line scanner for input containing CR characters. Terminators are LF, CR and
   * CRLF (a CR immediately followed by LF counts as one terminator), found as a
   * merge of two `indexOf` position streams so each character region is scanned
   * at most once per terminator kind — no regex and no whole-chunk CR-fold copy.
   *
   * A bare CR ending the input arms `pendingCR`: the first character of the next
   * `feed()` decides whether it was a CRLF pair split across chunks.
   *
   * Returns the index of any trailing partial line, or SCAN_ABORTED on overflow.
   */
  function scanMixed(chunk: string, start: number): number {
    let pos = start
    let nextLF = chunk.indexOf('\n', pos)
    let nextCR = chunk.indexOf('\r', pos)

    while (nextLF !== -1 || nextCR !== -1) {
      let lineEnd: number
      let terminatedByCR: boolean
      if (nextCR === -1 || (nextLF !== -1 && nextLF < nextCR)) {
        lineEnd = nextLF
        terminatedByCR = false
      } else {
        lineEnd = nextCR
        terminatedByCR = true
      }

      if (pos === lineEnd) {
        // Blank line: end-of-event marker.
        dispatchEvent()
      } else {
        processLineAt(chunk, pos, lineEnd)
        if (checkForBufferOverflow()) return SCAN_ABORTED
      }

      pos = lineEnd + 1
      if (terminatedByCR) {
        if (chunk.charCodeAt(pos) === LF) {
          // CRLF pair: the LF is the second half of this terminator.
          pos++
        } else if (pos >= chunk.length) {
          // Bare CR at the chunk boundary. Whether a LF follows is only knowable
          // on the next feed — remember it instead of dispatching a blank line.
          pendingCR = true
        }
      }

      if (nextLF !== -1 && nextLF < pos) nextLF = chunk.indexOf('\n', pos)
      if (nextCR !== -1 && nextCR < pos) nextCR = chunk.indexOf('\r', pos)
    }

    return pos
  }

  /**
   * Processes one complete (non-blank) line spanning `[start, end)` of `chunk`.
   * Shared by the LF-only and mixed-terminator scanners.
   */
  function processLineAt(chunk: string, start: number, end: number) {
    const firstCharCode = chunk.charCodeAt(start)

    if (isDataPrefix(chunk, start, firstCharCode)) {
      // 'data:'.length === 5, 'data: '.length === 6
      const valueStart = chunk.charCodeAt(start + 5) === SPACE ? start + 6 : start + 5
      const value = chunk.slice(valueStart, end)
      data = dataLines === 0 ? value : `${data}\n${value}`
      dataLines++
      return
    }

    if (isEventPrefix(chunk, start, firstCharCode)) {
      // 'event:'.length === 6, 'event: '.length === 7
      eventType =
        chunk.slice(chunk.charCodeAt(start + 6) === SPACE ? start + 7 : start + 6, end) || undefined
      return
    }

    parseLine(chunk, start, end)
  }

  function parseLine(chunk: string, start: number, end: number) {
    if (start === end) {
      dispatchEvent()
      return
    }

    const firstCharCode = chunk.charCodeAt(start)

    if (isDataPrefix(chunk, start, firstCharCode)) {
      // 'data:'.length === 5, 'data: '.length === 6
      const valueStart = chunk.charCodeAt(start + 5) === SPACE ? start + 6 : start + 5
      const value = chunk.slice(valueStart, end)
      data = dataLines === 0 ? value : `${data}\n${value}`
      dataLines++
      return
    }

    if (isEventPrefix(chunk, start, firstCharCode)) {
      // 'event:'.length === 6, 'event: '.length === 7
      eventType =
        chunk.slice(chunk.charCodeAt(start + 6) === SPACE ? start + 7 : start + 6, end) || undefined
      return
    }

    // Fast path for "id:" — 'i' = 105, 'd' = 100, ':' = 58
    if (
      firstCharCode === 105 &&
      chunk.charCodeAt(start + 1) === 100 &&
      chunk.charCodeAt(start + 2) === 58
    ) {
      // 'id:'.length === 3, 'id: '.length === 4
      const value = chunk.slice(chunk.charCodeAt(start + 3) === SPACE ? start + 4 : start + 3, end)
      // If the field value does not contain U+0000 NULL, then set the `ID` buffer to
      // the field value. Otherwise, ignore the field.
      if (!value.includes('\0')) id = value
      return
    }

    // Comment line — ':' = 58
    if (firstCharCode === 58) {
      if (onComment) {
        const line = chunk.slice(start, end)
        // skip ':' (+1), or ': ' (+2) when a space follows
        onComment(line.slice(chunk.charCodeAt(start + 1) === SPACE ? 2 : 1))
      }
      return
    }

    const line = chunk.slice(start, end)
    const fieldSeparatorIndex = line.indexOf(':')
    if (fieldSeparatorIndex === -1) {
      processField(line, '', line)
      return
    }

    const field = line.slice(0, fieldSeparatorIndex)
    // skip ':' (+1), or ': ' (+2) when a space follows
    const offset = line.charCodeAt(fieldSeparatorIndex + 1) === SPACE ? 2 : 1
    const value = line.slice(fieldSeparatorIndex + offset)
    processField(field, value, line)
  }

  function processField(field: string, value: string, line: string) {
    // Field names must be compared literally, with no case folding performed.
    switch (field) {
      case 'event':
        // Set the `event type` buffer to field value
        eventType = value || undefined
        break
      case 'data':
        data = dataLines === 0 ? value : `${data}\n${value}`
        dataLines++
        break
      case 'id':
        // If the field value does not contain U+0000 NULL, then set the last event ID buffer
        // to the field value. Otherwise, ignore the field.
        if (!value.includes('\0')) id = value
        break
      case 'retry':
        // If the field value consists of only ASCII digits, then interpret the field value as an
        // integer in base ten, and set the event stream's reconnection time to that integer.
        // Otherwise, ignore the field.
        if (/^\d+$/.test(value)) {
          onRetry?.(parseInt(value, 10))
        } else {
          onError?.(
            new ParseError(`Invalid \`retry\` value: "${value}"`, {
              type: 'invalid-retry',
              value,
              line,
            }),
          )
        }
        break
      default:
        // Otherwise, the field is ignored.
        onError?.(
          new ParseError(
            `Unknown field "${field.length > 20 ? `${field.slice(0, 20)}…` : field}"`,
            {type: 'unknown-field', field, value, line},
          ),
        )
        break
    }
  }

  function dispatchEvent() {
    if (id !== undefined) {
      onId?.(id)
    }

    if (dataLines > 0) {
      onEvent?.({
        id,
        event: eventType,
        data,
      })
    }

    id = undefined
    data = ''
    dataLines = 0
    eventType = undefined
  }

  function reset(options: {consume?: boolean} = {}) {
    if (options.consume && pendingFragments.length > 0) {
      const incompleteLine = pendingFragments.join('')
      parseLine(incompleteLine, 0, incompleteLine.length)
    }

    bomPrefix = ''
    id = undefined
    data = ''
    dataLines = 0
    eventType = undefined
    pendingFragments.length = 0
    pendingFragmentsLength = 0
    terminated = false
    skippingLine = false
    pendingCR = false
  }

  return {feed, reset}
}

/**
 * Checks if `chunk` starts with the literal `data:` at index `i`.
 *
 * Equivalent to `chunk.startsWith('data:', i)`, but benchmarks show this
 * hand-unrolled char-code comparison is ~20% faster on common event types.
 * The caller passes `firstCharCode` (the code at `i`) so it can be reused
 * across prefix checks.
 *
 * ASCII: 'd' = 100, 'a' = 97, 't' = 116, 'a' = 97, ':' = 58
 */
function isDataPrefix(chunk: string, i: number, firstCharCode: number): boolean {
  return (
    firstCharCode === 100 &&
    chunk.charCodeAt(i + 1) === 97 &&
    chunk.charCodeAt(i + 2) === 116 &&
    chunk.charCodeAt(i + 3) === 97 &&
    chunk.charCodeAt(i + 4) === 58
  )
}

/**
 * Checks if `chunk` starts with the literal `event:` at index `i`.
 *
 * See {@link isDataPrefix} for why this is hand-unrolled rather than using
 * `String.prototype.startsWith`.
 *
 * ASCII: 'e' = 101, 'v' = 118, 'e' = 101, 'n' = 110, 't' = 116, ':' = 58
 */
function isEventPrefix(chunk: string, i: number, firstCharCode: number): boolean {
  return (
    firstCharCode === 101 &&
    chunk.charCodeAt(i + 1) === 118 &&
    chunk.charCodeAt(i + 2) === 101 &&
    chunk.charCodeAt(i + 3) === 110 &&
    chunk.charCodeAt(i + 4) === 116 &&
    chunk.charCodeAt(i + 5) === 58
  )
}

function isPotentialField(line: string, field: string): boolean {
  let i = 1
  while (i < line.length && i < field.length) {
    if (line.charCodeAt(i) !== field.charCodeAt(i)) {
      return false
    }
    i++
  }

  return line.length <= field.length || line.charCodeAt(field.length) === 58
}
