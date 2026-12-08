/**
 * EventSource/Server-Sent Events parser
 * @see https://html.spec.whatwg.org/multipage/server-sent-events.html
 */
import {ParseError} from './errors.ts'
import type {EventSourceParser, ParserCallbacks} from './types.ts'

// ASCII codes used in the hot parsing paths.
const LF = 10
const CR = 13
const SPACE = 32

// oxlint-disable-next-line no-unused-vars
function noop(_arg: unknown) {
  // intentional noop
}

/**
 * The result of locating the first line break inside a chunk that follows a
 * carried (not yet terminated) line prefix.
 *
 * - `null`: no CR/LF in the chunk at all — the whole chunk extends the line.
 * - `{defer: true}`: the only break is a trailing CR at the very end of the
 *   chunk, which may be the first half of a CRLF pair split across feeds.
 * - `{end, len}`: a complete line terminator starts at `end` and spans `len`
 *   code units (1 for LF or bare CR, 2 for CRLF).
 */
type FirstBreak = {end: number; len: number} | {defer: true} | null

/**
 * Finds the first line terminator in `text` using the same ordering and
 * trailing-CR ambiguity rules as the spec-level scanner. Assumes the carried
 * prefix before `text` contains no line terminators (the caller resolves a
 * carried trailing CR separately).
 */
function findFirstBreak(text: string): FirstBreak {
  const lfIndex = text.indexOf('\n', 0)
  const crIndex = text.indexOf('\r', 0)

  if (lfIndex === -1 && crIndex === -1) {
    return null
  }

  if (crIndex !== -1 && (lfIndex === -1 || crIndex < lfIndex)) {
    // The earliest break is a CR. A CR sitting at the final code unit of the
    // available text is ambiguous: it may be a bare CR terminator or the
    // first half of a CRLF whose LF arrives with the next chunk.
    if (lfIndex === -1 && crIndex === text.length - 1) {
      return {defer: true}
    }
    if (text.charCodeAt(crIndex + 1) === LF) {
      return {end: crIndex, len: 2}
    }
    return {end: crIndex, len: 1}
  }

  // Earliest break is an LF.
  return {end: lfIndex!, len: 1}
}

/**
 * Creates a new EventSource parser.
 *
 * @param callbacks - Callbacks to invoke on different parsing events:
 *   - `onEvent` when a new event is parsed
 *   - `onError` when an error occurs
 *   - `onRetry` when a new reconnection interval has been sent from the server
 *   - `onComment` when a comment is encountered in the stream
 *
 * @returns A new EventSource parser, with `parse` and `reset` methods.
 * @public
 */
export function createParser(callbacks: ParserCallbacks): EventSourceParser {
  if (typeof callbacks === 'function') {
    throw new TypeError(
      '`callbacks` must be an object, got a function instead. Did you mean `{onEvent: fn}`?',
    )
  }

  const {onEvent = noop, onError = noop, onRetry = noop, onComment} = callbacks

  let isFirstChunk = true

  let id: string | undefined
  let data = ''
  let dataLines = 0
  let eventType: string | undefined

  /**
   * Pieces of the line currently being accumulated (everything after the last
   * consumed line terminator). The concatenation `pending.join('')` is the
   * pending line text. Pieces are pushed per `feed()` and joined at most once
   * — when the line's terminator arrives — so a multi-megabyte `data:` line
   * delivered in hundreds-of-bytes chunks is processed in linear time instead
   * of repeatedly copying a growing string.
   */
  let pending: string[] = []

  function resetEventBuffers() {
    id = undefined
    data = ''
    dataLines = 0
    eventType = undefined
  }

  /**
   * Feeds a chunk of the SSE stream to the parser. Any trailing text that does
   * not yet form a complete line is held back and prepended to the next chunk,
   * so callers can pass arbitrary slices of the stream without worrying about
   * line boundaries. Empty chunks are accepted and do not change state.
   *
   * The first chunk is handled by the BOM-aware entry point so a leading UTF-8
   * BOM (represented as the three code units U+00EF U+00BB U+00BF) can be
   * stripped before parsing begins.
   */
  function feed(chunk: string) {
    if (isFirstChunk) {
      isFirstChunk = false
      if (
        chunk.charCodeAt(0) === 0xef &&
        chunk.charCodeAt(1) === 0xbb &&
        chunk.charCodeAt(2) === 0xbf
      ) {
        chunk = chunk.slice(3)
      }
    }

    if (chunk.length === 0) {
      return
    }

    ingest(chunk)
  }

  /**
   * Incorporates one non-empty chunk into the streaming line buffer and runs
   * the line scanner over every complete line the chunk contains.
   */
  function ingest(chunk: string) {
    // A carried line may end in a CR that was deferred as a possible CRLF
    // first half. Resolve that boundary against the new chunk's first code
    // unit before scanning the chunk itself.
    if (pending.length > 0) {
      const lastPiece = pending[pending.length - 1]!
      if (lastPiece.charCodeAt(lastPiece.length - 1) === CR) {
        const carried = pending.length === 1 ? lastPiece : pending.join('')
        // The trailing CR is the terminator; the line content excludes it.
        parseLine(carried, 0, carried.length - 1)
        pending = []

        if (chunk.charCodeAt(0) === LF) {
          // The deferred CR plus this leading LF form one CRLF terminator.
          storeTail(processRange(chunk, 1))
        } else {
          // The deferred CR resolves as a bare-CR terminator.
          storeTail(processRange(chunk, 0))
        }
        return
      }
    }

    // A carried prefix exists and holds no terminator: the first line of this
    // chunk completes the carried line (or the chunk extends it further).
    if (pending.length > 0) {
      const breakAt = findFirstBreak(chunk)

      if (breakAt === null) {
        pending.push(chunk)
        return
      }

      if ('defer' in breakAt) {
        // The chunk ends with an ambiguous trailing CR; keep it carried.
        pending.push(chunk)
        return
      }

      const carried = pending.length === 1 ? pending[0]! : pending.join('')
      const line = carried + chunk.slice(0, breakAt.end)
      parseLine(line, 0, line.length)
      pending = []

      storeTail(processRange(chunk, breakAt.end + breakAt.len))
      return
    }

    // No carried line: the chunk is scanned directly.
    storeTail(processRange(chunk, 0))
  }

  function storeTail(tail: string) {
    pending = tail === '' ? [] : [tail]
  }

  /**
   * Scans the region `text[from..]` for complete SSE lines and dispatches
   * them. Returns the unterminated suffix (the new pending line), which the
   * caller stores as a single piece.
   *
   * The SSE spec permits three line terminators: `\n`, `\r`, and `\r\n`.
   * Pure-LF regions take the fast `indexOf('\n')` loop with inlined hot-path
   * branches; regions containing CR use a single forward scan so the total
   * work stays linear even for CR-only recordings fed as one large chunk.
   */
  function processRange(text: string, from: number): string {
    if (text.indexOf('\r', from) === -1) {
      return scanLf(text, from)
    }
    return scanCr(text, from)
  }

  /**
   * LF-only fast path. Each iteration jumps to the next LF with a native
   * `indexOf`, so every code unit is scanned a constant number of times.
   */
  function scanLf(text: string, from: number): string {
    let searchIndex = from

    let lfIndex = text.indexOf('\n', searchIndex)
    while (lfIndex !== -1) {
      // Blank line: end-of-event marker. Dispatch the accumulated event (if any)
      // and reset the buffered fields.
      if (searchIndex === lfIndex) {
        if (dataLines > 0) {
          onEvent({id, event: eventType, data})
        }
        resetEventBuffers()
        searchIndex = lfIndex + 1
        lfIndex = text.indexOf('\n', searchIndex)
        continue
      }

      const firstCharCode = text.charCodeAt(searchIndex)
      if (isDataPrefix(text, searchIndex, firstCharCode)) {
        // `data:` line — append the value to the event's data buffer.
        // 'data:'.length === 5, 'data: '.length === 6
        const valueStart =
          text.charCodeAt(searchIndex + 5) === SPACE ? searchIndex + 6 : searchIndex + 5
        const value = text.slice(valueStart, lfIndex)
        // Fast path within a fast path: if this is the first data line AND the
        // next char is another LF (i.e. `data:foo\n\n`), dispatch immediately
        // without ever writing to the `data` buffer. This is the shape of a
        // typical single-line SSE event (ChatGPT-style streams, etc.) and is
        // hot enough to be worth the duplication.
        if (dataLines === 0 && text.charCodeAt(lfIndex + 1) === LF) {
          onEvent({id, event: eventType, data: value})
          resetEventBuffers()
          searchIndex = lfIndex + 2
          lfIndex = text.indexOf('\n', searchIndex)
          continue
        }
        // Multi-line data: concatenate with newline separator per spec.
        data = dataLines === 0 ? value : `${data}\n${value}`
        dataLines++
      } else if (isEventPrefix(text, searchIndex, firstCharCode)) {
        // `event:` line — set the event type for the next dispatch. Per spec,
        // an empty value resets `event type` to its default (undefined here).
        // 'event:'.length === 6, 'event: '.length === 7
        eventType =
          text.slice(
            text.charCodeAt(searchIndex + 6) === SPACE ? searchIndex + 7 : searchIndex + 6,
            lfIndex,
          ) || undefined
      } else {
        // Everything else: `id:`, `retry:`, comment lines (`:` prefix), unknown
        // fields, or malformed lines. These go through the full per-line
        // parser, which handles the SSE field grammar in detail.
        parseLine(text, searchIndex, lfIndex)
      }

      searchIndex = lfIndex + 1
      lfIndex = text.indexOf('\n', searchIndex)
    }

    return text.slice(searchIndex)
  }

  /**
   * CR-aware scanner for regions containing at least one `\r`. Terminators
   * may be `\r`, `\n`, or `\r\n`; the regex matches a CRLF pair as a single
   * token (`\r` optionally followed by `\n`). The global regex walks the text
   * once in native code, so CR-heavy and mixed-ending streams stay linear
   * instead of repeating end-of-buffer searches per line. A fresh regex is
   * created per call so re-entrant `feed()` calls from callbacks cannot share
   * mutable `lastIndex` state.
   */
  function scanCr(text: string, from: number): string {
    const terminatorPattern = /\r\n?|\n/g
    terminatorPattern.lastIndex = from

    let lineStart = from
    let match: RegExpExecArray | null
    while ((match = terminatorPattern.exec(text)) !== null) {
      const terminatorIndex = match.index
      const token = match[0]

      // A trailing `\r` at the very end of the available text is ambiguous: it
      // could be a bare-CR terminator, or the first half of a `\r\n` whose
      // `\n` arrives in the next chunk. Defer until we see more input by
      // leaving `lineStart` (and therefore the returned tail) on this line.
      if (token === '\r' && terminatorIndex === text.length - 1) {
        break
      }

      parseLine(text, lineStart, terminatorIndex)
      lineStart = terminatorIndex + token.length
    }

    return text.slice(lineStart)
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
      id = value.includes('\0') ? undefined : value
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
        id = value.includes('\0') ? undefined : value
        break
      case 'retry':
        // If the field value consists of only ASCII digits, then interpret the field value as an
        // integer in base ten, and set the event stream's reconnection time to that integer.
        // Otherwise, ignore the field.
        if (/^\d+$/.test(value)) {
          onRetry(parseInt(value, 10))
        } else {
          onError(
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
        onError(
          new ParseError(
            `Unknown field "${field.length > 20 ? `${field.slice(0, 20)}…` : field}"`,
            {type: 'unknown-field', field, value, line},
          ),
        )
        break
    }
  }

  function dispatchEvent() {
    if (dataLines > 0) {
      onEvent({
        id,
        event: eventType,
        data,
      })
    }

    resetEventBuffers()
  }

  function reset(options: {consume?: boolean} = {}) {
    if (pending.length > 0 && options.consume) {
      // Flush the carried (not newline-terminated) line exactly as a final
      // `parseLine` over the accumulated buffer would. Note this deliberately
      // includes a deferred trailing CR in the line text, matching the
      // historical behavior.
      const line = pending.length === 1 ? pending[0]! : pending.join('')
      if (line.length > 0) {
        parseLine(line, 0, line.length)
      }
    }

    isFirstChunk = true
    resetEventBuffers()
    pending = []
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
