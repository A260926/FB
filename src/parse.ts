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

  // Set when a `\r` terminated a line at the very end of a chunk. That `\r` may be the
  // first half of a `\r\n` whose `\n` lands in the next chunk; per the SSE spec a single
  // `\n` immediately following a `\r` belongs to the same line terminator, so it must be
  // swallowed instead of being mistaken for an empty line. The flag is kept across
  // empty chunks, since an empty chunk carries no characters to disambiguate it.
  let skipNextLineFeed = false

  /**
   * Feeds a chunk of the SSE stream to the parser. Any trailing bytes that do
   * not yet form a complete line are held back and prepended to the next chunk,
   * so callers can pass arbitrary slices of the stream without worrying about
   * line boundaries.
   *
   * Every callback fires during the `feed()` call in which the terminating character
   * of its line arrives. A `\r` terminates a line on its own; a `\n` directly after it
   * is consumed as part of the same `\r\n` terminator and does not open a new line.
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

    // A `\r` from a previous chunk may have been the first half of a split `\r\n`.
    // Empty chunks must not consume the flag — they say nothing about what follows.
    if (skipNextLineFeed) {
      if (chunk.length === 0) {
        checkForBufferOverflow()
        return
      }
      skipNextLineFeed = false
      if (chunk.charCodeAt(0) === LF) {
        chunk = chunk.slice(1)
      }
    }

    let index = 0

    // We are discarding a line that cannot become a valid SSE field. Skip to its
    // terminator; its terminator is consumed like any other.
    if (skippingLine) {
      if (chunk.length === 0) {
        checkForBufferOverflow()
        return
      }

      const lineEnd = findLineEnd(chunk, 0)
      if (lineEnd === -1) {
        checkForBufferOverflow()
        return
      }

      if (lineEnd === chunk.length - 1 && chunk.charCodeAt(lineEnd) === CR) {
        skipNextLineFeed = true
      }
      skippingLine = false
      index = lineEnd + terminatorLength(chunk, lineEnd)
    }

    // A line was started by a previous feed. Once its terminator arrives, join the
    // buffered fragments with the head of this chunk exactly once.
    if (pendingFragmentsLength > 0) {
      const lineEnd = findLineEnd(chunk, index)
      if (lineEnd === -1) {
        appendPending(chunk.slice(index))
        checkForBufferOverflow()
        return
      }

      const line = pendingFragments.join('') + chunk.slice(index, lineEnd)
      pendingFragments.length = 0
      pendingFragmentsLength = 0
      processLine(line, 0, line.length)

      if (checkForBufferOverflow()) return

      if (lineEnd === chunk.length - 1 && chunk.charCodeAt(lineEnd) === CR) {
        skipNextLineFeed = true
      }
      index = lineEnd + terminatorLength(chunk, lineEnd)
    }

    const remainder = processChunk(chunk, index)
    if (remainder < 0) {
      // `maxBufferSize` overflowed mid-chunk; the parser is now terminated.
      return
    }

    if (remainder < chunk.length) {
      const trailing = chunk.slice(remainder)
      if (shouldBufferTrailing(trailing, onComment !== undefined)) {
        pendingFragments.push(trailing)
        pendingFragmentsLength = trailing.length
      } else {
        // Discard this partial line; it can never produce a valid SSE field.
        skippingLine = true
      }
    }

    checkForBufferOverflow()
  }

  // Appends a terminator-free fragment to the pending line, discarding the whole line
  // once its prefix proves it can never become a `data`, `event`, `id` or `retry` field.
  function appendPending(fragment: string) {
    if (fragment === '') return

    if (pendingFragmentsLength < MAX_FIELD_PREFIX_LENGTH) {
      const head =
        pendingFragments.join('') +
        fragment.slice(0, MAX_FIELD_PREFIX_LENGTH - pendingFragmentsLength)
      if (!shouldBufferTrailing(head, onComment !== undefined)) {
        pendingFragments.length = 0
        pendingFragmentsLength = 0
        skippingLine = true
        return
      }
    }

    pendingFragments.push(fragment)
    pendingFragmentsLength += fragment.length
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
    skipNextLineFeed = false
    onError?.(
      new ParseError(`Buffered data exceeded max buffer size of ${maxBufferSize} characters`, {
        type: 'max-buffer-size-exceeded',
      }),
    )
    return true
  }

  /**
   * Scans `chunk` from `start`, dispatching each complete line as its terminator is
   * reached. The SSE spec permits three line terminators: `\n`, `\r`, and `\r\n`.
   *
   * The nearest `\r` and `\n` positions are tracked incrementally, so each character
   * of the chunk is visited once regardless of whether line endings are LF-only (the
   * common case) or mixed. Returns the index at which the unterminated remainder
   * begins, or `-1` when the parser was terminated by a buffer overflow.
   */
  function processChunk(chunk: string, start: number): number {
    const length = chunk.length
    let crIndex = chunk.indexOf('\r', start)
    let lfIndex = chunk.indexOf('\n', start)
    let lineStart = start

    while (crIndex !== -1 || lfIndex !== -1) {
      let lineEnd: number
      if (crIndex === -1) {
        lineEnd = lfIndex
      } else if (lfIndex === -1) {
        lineEnd = crIndex
      } else {
        lineEnd = crIndex < lfIndex ? crIndex : lfIndex
      }

      let next: number
      if (chunk.charCodeAt(lineEnd) === CR) {
        if (chunk.charCodeAt(lineEnd + 1) === LF) {
          // `\r\n` in the same chunk: one terminator, no extra empty line.
          next = lineEnd + 2
        } else {
          next = lineEnd + 1
          if (lineEnd === length - 1) {
            // A `\n` in the next non-empty chunk belongs to this terminator.
            skipNextLineFeed = true
          }
        }
      } else {
        next = lineEnd + 1
      }

      if (lineStart === lineEnd) {
        // Blank line: end-of-event marker.
        dispatchEvent()
      } else {
        processLine(chunk, lineStart, lineEnd)
      }

      if (checkForBufferOverflow()) return -1

      lineStart = next
      if (crIndex !== -1 && crIndex < next) crIndex = chunk.indexOf('\r', next)
      if (lfIndex !== -1 && lfIndex < next) lfIndex = chunk.indexOf('\n', next)
    }

    return lineStart
  }

  function processLine(chunk: string, start: number, end: number) {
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
    if (options.consume && pendingFragmentsLength > 0) {
      const incompleteLine = pendingFragments.join('')
      processLine(incompleteLine, 0, incompleteLine.length)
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
    skipNextLineFeed = false
  }

  return {feed, reset}
}

/**
 * Returns the index of the first `\r` or `\n` at or after `start`, or -1 when the
 * chunk has no line terminator left.
 */
function findLineEnd(chunk: string, start: number): number {
  const crIndex = chunk.indexOf('\r', start)
  const lfIndex = chunk.indexOf('\n', start)
  if (crIndex === -1) return lfIndex
  if (lfIndex === -1) return crIndex
  return crIndex < lfIndex ? crIndex : lfIndex
}

/** Returns the number of characters forming the line terminator at `lineEnd`. */
function terminatorLength(chunk: string, lineEnd: number): number {
  return chunk.charCodeAt(lineEnd) === CR && chunk.charCodeAt(lineEnd + 1) === LF ? 2 : 1
}

function shouldBufferTrailing(trailing: string, collectComments: boolean) {
  const firstCharCode = trailing.charCodeAt(0)
  return (
    (firstCharCode === 58 && collectComments) ||
    (firstCharCode === 100 && isPotentialField(trailing, 'data')) ||
    (firstCharCode === 101 && isPotentialField(trailing, 'event')) ||
    (firstCharCode === 105 && isPotentialField(trailing, 'id')) ||
    (firstCharCode === 114 && isPotentialField(trailing, 'retry'))
  )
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
