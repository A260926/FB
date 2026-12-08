/**
 * EventSource/Server-Sent Events parser
 * @see https://html.spec.whatwg.org/multipage/server-sent-events.html
 */
import {ParseError} from './errors.ts'
import type {EventSourceParser, ParserConfig} from './types.ts'

// ASCII codes used in the hot parsing paths.
const LF = 10
const CR = 13
const SPACE = 32
const MAX_FIELD_PREFIX_LENGTH = 6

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
  // Stored as an array of the original chunks and only joined when a line terminator
  // arrives. Concatenating per-feed (`prefix + chunk`) is O(N²) when a single SSE line
  // spans many chunks (e.g. a large `data:` payload streamed in tiny slices). Buffering
  // as fragments + joining once makes the same workload linear.
  //
  // The fragments are never line-ending-normalized: `\n`, bare `\r` and `\r\n` are all
  // recognized in place, including a CRLF pair whose CR and LF arrive in separate feeds.
  // That is what makes the callback stream independent of how a proxy re-chunks input.
  const pendingFragments: string[] = []

  // Running total of `pendingFragments` lengths, kept in sync with the array so the
  // `maxBufferSize` check doesn't have to walk the fragment list on every feed.
  let pendingFragmentsLength = 0

  // Set when the previously processed line ended with a bare `\r` that was the last
  // character available. The CR already terminated its line; if the next feed starts with
  // `\n` it is the second half of the split CRLF pair and must be swallowed. Any other
  // character confirms the CR was a standalone terminator.
  let awaitingLineFeed = false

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

  /**
   * Feeds a chunk of the SSE stream to the parser. Any trailing bytes that do
   * not yet form a complete line are held back and prepended to the next chunk,
   * so callers can pass arbitrary slices of the stream without worrying about
   * line boundaries.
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

    // An empty feed carries no bytes and must not disturb any pending state - in
    // particular, a split CRLF pair stays open until real input arrives.
    if (chunk === '') {
      return
    }

    // Complete a CRLF pair split across feeds: the CR half already terminated the previous
    // line, so a leading LF here carries no line of its own. A different first character
    // means the CR was a standalone terminator and this chunk begins a fresh line.
    if (awaitingLineFeed) {
      awaitingLineFeed = false
      if (chunk.charCodeAt(0) === LF) {
        chunk = chunk.slice(1)
        if (chunk === '') {
          return
        }
      }
    }

    // Rare resume state from a prior chunk boundary: a line being discarded. The actual
    // handling lives out-of-line in `resumeAfterSkip`.
    if (skippingLine) {
      chunk = resumeAfterSkip(chunk)
      if (!chunk) {
        return
      }
    }

    // Hot path: no buffered prefix from a prior partial line.
    if (!pendingFragments.length) {
      // Pure LF text (including a chunk with no terminator at all) needs only one indexOf
      // cursor - the tight loop the original single-buffer parser used.
      if (chunk.indexOf('\r') === -1) {
        storeTrailing(processLinesLf(chunk))
        checkForBufferOverflow(true)
        return
      }

      // Chunk with CR/CRLF terminators (possibly mixed with LF). Scan it in place without
      // normalizing the line endings first.
      storeTrailing(processLinesWithCr(chunk))
      checkForBufferOverflow(true)
      return
    }

    // We have a buffered prefix. If this chunk also has no terminator, append to the
    // buffer without concatenating — that's the O(N²) trap we're avoiding (large single
    // `data:` payload split across many tiny chunks).
    if (chunk.indexOf('\n') === -1 && chunk.indexOf('\r') === -1) {
      if (pendingFragmentsLength < MAX_FIELD_PREFIX_LENGTH) {
        const head =
          pendingFragments.join('') +
          chunk.slice(0, MAX_FIELD_PREFIX_LENGTH - pendingFragmentsLength)
        if (!shouldBufferTrailing(head)) {
          pendingFragments.length = 0
          pendingFragmentsLength = 0
          skippingLine = true
          return
        }
      }
      pendingFragments.push(chunk)
      pendingFragmentsLength += chunk.length
      checkForBufferOverflow(true)
      return
    }

    // Terminator arrived. Join the accumulated fragments + this chunk once, process, and
    // buffer any new trailing partial line.
    pendingFragments.push(chunk)
    const input = pendingFragments.join('')
    pendingFragments.length = 0
    pendingFragmentsLength = 0
    storeTrailing(input.indexOf('\r') === -1 ? processLinesLf(input) : processLinesWithCr(input))
    checkForBufferOverflow(true)
  }

  // Out-of-line handler for the rare post-boundary state: we are discarding an invalid
  // line until its terminator arrives. Returns the remaining chunk to parse ('' if this
  // chunk was fully consumed). Handles LF, CRLF and bare CR (including one split across
  // feeds via the `awaitingLineFeed` state).
  function resumeAfterSkip(chunk: string): string {
    const lf = chunk.indexOf('\n')
    const cr = chunk.indexOf('\r')
    if (lf === -1 && cr === -1) {
      return ''
    }

    skippingLine = false
    if (cr !== -1 && (lf === -1 || cr < lf)) {
      // A CRLF pair consumes two characters; a bare CR consumes one. A bare CR that is the
      // last character may still get its LF half in the next feed.
      if (chunk.charCodeAt(cr + 1) === LF) {
        return chunk.slice(cr + 2)
      }
      if (cr === chunk.length - 1) {
        awaitingLineFeed = true
        return ''
      }
      return chunk.slice(cr + 1)
    }

    return chunk.slice(lf! + 1)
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
  //
  // At a feed boundary (`atFeedBoundary`) both the surviving partial line and the
  // accumulated event data count against the limit - those bytes are genuinely held
  // across `feed()` calls. Mid-chunk, only the event data counts: the rest of the chunk
  // is still being processed, not buffered, so a one-shot chunk larger than the limit is
  // accepted exactly as it was before the streaming rewrite.
  function checkForBufferOverflow(atFeedBoundary: boolean) {
    if (terminated) return true
    if (maxBufferSize === undefined) return false
    const buffered = atFeedBoundary ? pendingFragmentsLength : 0
    if (buffered + data.length <= maxBufferSize) return false

    terminated = true
    pendingFragments.length = 0
    pendingFragmentsLength = 0
    id = undefined
    data = ''
    dataLines = 0
    eventType = undefined
    skippingLine = false
    awaitingLineFeed = false
    onError?.(
      new ParseError(`Buffered data exceeded max buffer size of ${maxBufferSize} characters`, {
        type: 'max-buffer-size-exceeded',
      }),
    )
    return true
  }

  /**
   * Splits an LF-only `chunk` into SSE lines and dispatches each to the appropriate
   * handler. Returns any trailing bytes that did not terminate with a line break, so the
   * caller can buffer them for the next chunk.
   *
   * This is the hot loop for the common LF-only transport and is kept structurally
   * identical to a single-cursor `indexOf('\n')` scan with the data/event fast paths
   * inlined.
   */
  function processLinesLf(chunk: string): string {
    let searchIndex = 0

    let lfIndex = chunk.indexOf('\n', searchIndex)
    while (lfIndex !== -1) {
      // Blank line: end-of-event marker. Dispatch the accumulated event (if any)
      // and reset the buffered fields. This is hoisted out of `parseLine` because
      // it's the single most common line shape after `data:` lines.
      if (searchIndex === lfIndex) {
        if (id !== undefined) {
          onId?.(id)
        }
        if (dataLines > 0) {
          onEvent?.({id, event: eventType, data})
        }
        id = undefined
        data = ''
        dataLines = 0
        eventType = undefined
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
        // typical single-line SSE event (ChatGPT-style streams, etc.) and is hot
        // enough to be worth the duplication.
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
      if (checkForBufferOverflow(false)) return ''
      searchIndex = lfIndex + 1
      lfIndex = chunk.indexOf('\n', searchIndex)
    }
    return chunk.slice(searchIndex)
  }

  /**
   * Splits a chunk that contains CR terminators into SSE lines, recognizing `\n`, bare
   * `\r` and `\r\n` in place - no upfront line-ending normalization, which would allocate
   * a full copy of every CR-containing chunk.
   *
   * Each cursor is an `indexOf`, so every input position is scanned at most twice and the
   * whole pass stays linear. A bare CR that is the final character terminates its line and
   * arms `awaitingLineFeed` so a leading LF in the next feed is recognized as its partner.
   */
  function processLinesWithCr(chunk: string): string {
    let searchIndex = 0

    // Cached cursor positions. A -1 result ("absent in the rest of the chunk") is kept, so a
    // CR-only chunk never re-runs the LF scan (and vice versa) - re-scanning per line would
    // be quadratic on chunks where one of the two terminators is missing or far away.
    let lfPos = chunk.indexOf('\n')
    let crPos = chunk.indexOf('\r')

    for (;;) {
      if (lfPos !== -1 && lfPos < searchIndex) {
        lfPos = chunk.indexOf('\n', searchIndex)
      }
      if (crPos !== -1 && crPos < searchIndex) {
        crPos = chunk.indexOf('\r', searchIndex)
      }
      if (lfPos === -1 && crPos === -1) {
        break
      }

      let lineEnd: number
      let terminatorLength: number
      if (crPos === -1 || (lfPos !== -1 && lfPos < crPos)) {
        lineEnd = lfPos
        terminatorLength = 1
      } else {
        lineEnd = crPos
        terminatorLength = chunk.charCodeAt(crPos + 1) === LF ? 2 : 1
      }
      // Only a bare CR (not an LF, not a complete CRLF) can be the first half of a pair
      // split across feeds. A trailing LF terminator needs no partner in the next feed.
      const bareCRAtEnd = terminatorLength === 1 && crPos === lineEnd

      // Blank line: end-of-event marker. Hoisted out of `parseLine` as the single most
      // common line shape after `data:` lines.
      if (searchIndex === lineEnd) {
        dispatchEvent()
        searchIndex = lineEnd + terminatorLength
        if (bareCRAtEnd && lineEnd === chunk.length - 1) {
          awaitingLineFeed = true
          return ''
        }
        continue
      }

      const firstCharCode = chunk.charCodeAt(searchIndex)
      if (isDataPrefix(chunk, searchIndex, firstCharCode)) {
        // 'data:'.length === 5, 'data: '.length === 6
        const valueStart =
          chunk.charCodeAt(searchIndex + 5) === SPACE ? searchIndex + 6 : searchIndex + 5
        const value = chunk.slice(valueStart, lineEnd)
        const afterTerminator = lineEnd + terminatorLength

        // Single-line event immediately followed by a blank line: dispatch without
        // touching the `data` buffer, mirroring the LF fast path.
        const blankCode = chunk.charCodeAt(afterTerminator)
        if (dataLines === 0 && (blankCode === LF || blankCode === CR)) {
          const blankLength =
            blankCode === CR && chunk.charCodeAt(afterTerminator + 1) === LF ? 2 : 1
          if (id !== undefined) {
            onId?.(id)
          }
          onEvent?.({id, event: eventType, data: value})
          id = undefined
          data = ''
          eventType = undefined
          searchIndex = afterTerminator + blankLength
          if (blankCode === CR && blankLength === 1 && afterTerminator === chunk.length - 1) {
            awaitingLineFeed = true
            return ''
          }
          continue
        }

        data = dataLines === 0 ? value : `${data}\n${value}`
        dataLines++
      } else if (isEventPrefix(chunk, searchIndex, firstCharCode)) {
        // 'event:'.length === 6, 'event: '.length === 7
        eventType =
          chunk.slice(
            chunk.charCodeAt(searchIndex + 6) === SPACE ? searchIndex + 7 : searchIndex + 6,
            lineEnd,
          ) || undefined
      } else {
        parseLine(chunk, searchIndex, lineEnd)
      }

      if (checkForBufferOverflow(false)) return ''

      searchIndex = lineEnd + terminatorLength

      // A bare CR in the final position terminated the line; the next feed may begin with
      // its LF partner. Nothing remains buffered after it.
      if (bareCRAtEnd && lineEnd === chunk.length - 1) {
        awaitingLineFeed = true
        return ''
      }
    }

    return chunk.slice(searchIndex)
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
        // If the field value does not contain U+0000 NULL, then set the `ID` buffer to
        // the field value. Otherwise, ignore the field.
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
    if (options.consume && !skippingLine && pendingFragments.length > 0) {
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
    awaitingLineFeed = false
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
