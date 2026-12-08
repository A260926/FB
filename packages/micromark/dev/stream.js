/**
 * @import {Encoding, Value} from 'micromark-util-types'
 */

/**
 * @typedef {import('micromark-util-types').Options} Options
 */

/**
 * @callback Callback
 *   Function called when write was successful.
 * @returns {undefined}
 *   Nothing.
 *
 * @typedef PipeOptions
 *   Configuration for piping.
 * @property {boolean | null | undefined} [end]
 *   Whether to end the destination stream when the source stream ends.
 *
 * @typedef {Omit<NodeJS.ReadableStream & NodeJS.WritableStream, 'isPaused' | 'pause' | 'read' | 'resume' | 'setEncoding' | 'unpipe' | 'unshift' | 'wrap'>} MinimalDuplex
 *   Duplex stream.
 */

import {EventEmitter} from 'node:events'
import {normalizeIdentifier} from 'micromark-util-normalize-identifier'
import {compile} from './lib/compile.js'
import {parse} from './lib/parse.js'
import {postprocess} from './lib/postprocess.js'
import {preprocess} from './lib/preprocess.js'
import {micromark} from './index.js'

/**
 * Number of input characters that must accumulate between commit attempts.
 *
 * Each commit renders the certified prefix, so the total work grows roughly
 * like N² / (2 · COMMIT_BYTES); 32 KiB keeps that bounded while the tail held
 * until `end()` is only a few percent of a one-megabyte answer.
 */
const COMMIT_BYTES = 32 * 1024

/**
 * Token types whose source ranges are opaque or already self-contained with
 * respect to the only backward dependency in the stock CommonMark pipeline:
 * link/image reference definitions.  A `[` inside one of these ranges is part
 * of code, raw HTML, a definition, or a media construct that resolved within
 * the prefix.
 */
const SAFE_RANGE_TYPES = new Set([
  'link',
  'image',
  'definition',
  'codeText',
  'codeFenced',
  'codeIndented',
  'htmlFlow',
  'htmlText'
])

/**
 * Copy a string into a flat, independent string.
 *
 * `String#slice` returns a `SlicedString` that keeps its parent alive; when a
 * consumer accumulates chunks with `+=`, those parents (each a full prefix
 * render) would stay reachable.  Splitting and joining materializes a flat
 * string with identical code units.
 *
 * @param {string} value
 *   Value.
 * @returns {string}
 *   Flat copy.
 */
function flatCopy(value) {
  return value.split('').join('')
}

/**
 * Create a duplex (readable and writable) stream.
 *
 * The stream accumulates the written markdown and periodically certifies the
 * longest safe prefix of the *actual* input received so far: it must end at a
 * grammar-safe top-level blank-line boundary and every reference construct in
 * it must resolve through a definition inside the prefix.  That prefix is
 * rendered with the same pipeline as `micromark`, and the newly added HTML
 * suffix is emitted as a flat `data` chunk.  A prefix that still depends on
 * input that has not arrived (notably a reference to a definition written
 * later) is not emitted; at `end()` the canonical `micromark(fullDocument,
 * options)` render supplies the remaining suffix.
 *
 * Because every early chunk is a byte-exact prefix of the canonical output,
 * the concatenation of all `data` chunks is always equal to
 * `micromark` on the complete input, regardless of how the input was chunked.
 *
 * @param {Options | null | undefined} [options]
 *   Configuration (optional).
 * @returns {MinimalDuplex}
 *   Duplex stream.
 */
export function stream(options) {
  const settings = options || undefined
  // Syntax/HTML extensions may introduce their own cross-block dependencies
  // (for example footnote definitions).  The conservative path buffers
  // everything and emits the canonical result at `end()`, which is always
  // correct.  The incremental prefix committer is only used for the stock
  // CommonMark pipeline, where the only backward dependency is link/image
  // reference definitions and the risk scan below accounts for them.
  const incremental =
    !settings ||
    (!settings.extensions?.length && !settings.htmlExtensions?.length)

  /** @type {Array<string>} */
  let tail = []
  /** @type {string} */
  let base = ''
  /** @type {number} */
  let total = 0
  /** @type {number} */
  let lastCommitTotal = 0
  /** @type {number} */
  let emittedLength = 0
  /** @type {number} */
  let committedSourceLength = 0
  /** @type {boolean} */
  let ended = false
  /** @type {TextDecoder} */
  const utf8Decoder = new TextDecoder('utf-8', {stream: true})
  /** @type {Map<string, TextDecoder>} */
  const decoders = new Map()

  const emitter = /** @type {MinimalDuplex} */ (new EventEmitter())
  // @ts-expect-error: fine.
  emitter.end = end
  emitter.pipe = pipe
  emitter.readable = true
  emitter.writable = true
  // @ts-expect-error: fine.
  emitter.write = write

  return emitter

  /**
   * Decode a `Uint8Array` chunk with a stateful decoder so a multibyte
   * sequence split across writes is reassembled.
   *
   * @param {Uint8Array} chunk
   *   Chunk.
   * @param {Encoding | null | undefined} [encoding]
   *   Character encoding.
   * @returns {string}
   *   Decoded text.
   */
  function decodeChunk(chunk, encoding) {
    // UTF-8 is the default and its aliases must share one streaming decoder
    // so a multibyte sequence split across writes is reassembled even when
    // the encoding label is spelled differently on different writes.
    if (
      encoding == null ||
      encoding === 'utf8' ||
      encoding === 'utf-8' ||
      encoding === 'UTF-8' ||
      encoding === 'UTF8'
    ) {
      return utf8Decoder.decode(chunk, {stream: true})
    }

    let decoder = decoders.get(encoding)
    if (!decoder) {
      decoder = new TextDecoder(encoding, {stream: true})
      decoders.set(encoding, decoder)
    }

    return decoder.decode(chunk, {stream: true})
  }

  /**
   * Flush all streaming decoders at the end of input.
   *
   * @returns {string}
   *   Any remaining decoded bytes.
   */
  function flushDecoders() {
    let rest = utf8Decoder.decode()
    for (const decoder of decoders.values()) {
      rest += decoder.decode()
    }

    return rest
  }

  /**
   * Get the complete text received so far, coalescing the accumulated pieces.
   *
   * @returns {string}
   *   Full text.
   */
  function allText() {
    if (tail.length === 0) {
      return base
    }

    const joined = base + tail.join('')
    base = joined
    tail = []
    return joined
  }

  /**
   * Write a chunk into memory.
   *
   * @overload
   * @param {Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Encoding | null | undefined} [encoding]
   *   Character encoding to understand `chunk` as when it’s a `Uint8Array`
   *   (`string`, default: `'utf8'`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   *
   * @overload
   * @param {Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   *
   * @param {Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Callback | Encoding | null | undefined} [encoding]
   *   Character encoding to understand `chunk` as when it’s a `Uint8Array`
   *   (`string`, default: `'utf8'`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   */
  function write(chunk, encoding, callback) {
    if (typeof encoding === 'function') {
      callback = encoding
      encoding = undefined
    }

    if (ended) {
      throw new Error('Did not expect `write` after `end`')
    }

    if (chunk != null && chunk !== '') {
      const text =
        typeof chunk === 'string'
          ? chunk
          : decodeChunk(/** @type {Uint8Array} */ (chunk), encoding)
      tail.push(text)
      total += text.length
    }

    if (incremental && total - lastCommitTotal >= COMMIT_BYTES) {
      lastCommitTotal = total
      commit()
    }

    if (callback) {
      callback()
    }

    // Signal successful write.
    return true
  }

  /**
   * End the writing.
   *
   * Passes all arguments as a final `write`.
   *
   * @overload
   * @param {Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Encoding | null | undefined} [encoding]
   *   Character encoding to understand `chunk` as when it’s a `Uint8Array`
   *   (`string`, default: `'utf8'`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   *
   * @overload
   * @param {Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   *
   * @overload
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   *
   * @param {Callback | Value | null | undefined} [chunk]
   *   Slice of markdown to parse (`string` or `Uint8Array`).
   * @param {Callback | Encoding | null | undefined} [encoding]
   *   Character encoding to understand `chunk` as when it’s a `Uint8Array`
   *   (`string`, default: `'utf8'`).
   * @param {Callback | null | undefined} [callback]
   *   Function called when write was successful.
   * @returns {boolean}
   *   Whether write was successful.
   */
  function end(chunk, encoding, callback) {
    if (typeof chunk === 'function') {
      encoding = chunk
      chunk = undefined
    }

    if (typeof encoding === 'function') {
      callback = encoding
      encoding = undefined
    }

    if (ended) {
      return true
    }

    write(chunk, encoding, callback)

    const trailing = flushDecoders()
    if (trailing) {
      tail.push(trailing)
      total += trailing.length
    }

    const full = allText()
    // The canonical result: the exact same function the caller compares
    // against, so the remaining suffix always makes the concatenation equal
    // to `micromark(full, options)` byte for byte.
    const result = micromark(full, settings)
    const rest = flatCopy(result.slice(emittedLength))

    if (rest.length > 0) {
      emitter.emit('data', rest)
      emittedLength += rest.length
    }

    emitter.emit('end')
    ended = true
    return true
  }

  /**
   * Run the stock pipeline on `text`, returning the HTML, post-processed
   * events and the link-definition ledger.
   *
   * @param {string} text
   *   Text.
   * @returns {{html: string, events: Array<import('micromark-util-types').Event>, defined: Array<string>}}
   *   Result.
   */
  function renderPrefix(text) {
    const parser = parse(settings)
    const events = postprocess(
      parser.document().write(preprocess()(text, undefined, true))
    )
    const html = compile(settings)(events)
    return {html, events, defined: parser.defined}
  }

  /**
   * Find the end offsets of every blank line in `text` using a plain scan.
   *
   * @param {string} text
   *   Text.
   * @returns {Array<number>}
   *   Boundary offsets (right after the blank line's line ending).
   */
  function textualBlankBoundaries(text) {
    /** @type {Array<number>} */
    const boundaries = []
    const length = text.length
    let lineStart = 0
    let index = 0

    while (index < length) {
      const code = text.charCodeAt(index)

      if (code === 13 || code === 10) {
        const eolLength = code === 13 && text.charCodeAt(index + 1) === 10 ? 2 : 1
        const line = text.slice(lineStart, index)

        if (/^[ \t]*$/.test(line)) {
          boundaries.push(index + eolLength)
        }

        index += eolLength
        lineStart = index
      } else {
        index++
      }
    }

    return boundaries
  }

  /**
   * Collect the end offsets of top-level (depth zero) blank-line events.
   *
   * These are grammar-safe cut points: a blank line inside a fenced code
   * block, an HTML block or an open container stays part of that block's
   * token and does not appear here.
   *
   * @param {Array<import('micromark-util-types').Event>} events
   *   Post-processed events.
   * @returns {Array<number>}
   *   Boundary offsets in ascending order.
   */
  function topLevelBlankBoundaries(events) {
    /** @type {Array<number>} */
    const boundaries = []
    let depth = 0

    for (const event of events) {
      if (event[0] === 'enter') {
        depth++
      } else {
        depth--
        const token = event[1]
        if (token.type === 'lineEndingBlank' && depth === 0 && token.end) {
          boundaries.push(token.end.offset)
        }
      }
    }

    return boundaries
  }

  /**
   * Mark source ranges whose brackets are irrelevant to forward reference
   * resolution (code, raw HTML, definitions and already resolved media).
   *
   * @param {string} text
   *   Text.
   * @param {Array<import('micromark-util-types').Event>} events
   *   Post-processed events.
   * @returns {Uint8Array}
   *   Mask, `1` at covered offsets.
   */
  function coveredMask(text, events) {
    const covered = new Uint8Array(text.length)

    for (const event of events) {
      const token = event[1]
      if (SAFE_RANGE_TYPES.has(token.type) && token.start && token.end) {
        const start = token.start.offset
        const end = Math.min(token.end.offset, text.length)
        for (let offset = start; offset < end; offset++) {
          covered[offset] = 1
        }
      }
    }

    return covered
  }

  /**
   * Find the matching closing `]` for a bracket group opened at `start`.
   * Backslash escapes and nested balanced brackets are handled.
   *
   * @param {string} text
   *   Text.
   * @param {number} start
   *   Offset of the opening `[`.
   * @returns {number | undefined}
   *   Offset of the matching `]`, or `undefined` when unbalanced.
   */
  function matchBracket(text, start) {
    const length = text.length
    let depth = 0
    let index = start

    while (index < length) {
      const code = text.charCodeAt(index)

      if (code === 92 /* `\` */) {
        index += 2
        continue
      }

      if (code === 91 /* `[` */) {
        depth++
      } else if (code === 93 /* `]` */) {
        depth--
        if (depth === 0) {
          return index
        }
      }

      index++
    }

    return undefined
  }

  /**
   * Find bracket constructs in `text` that may resolve only through a link
   * definition not present in `ledger`.
   *
   * Every such bracket is a correctness hazard for early emission: the
   * prefix's standalone render would keep the literal fallback while the
   * complete document may turn it into a link.  Inline resources (`[a](u)`)
   * are local and are not flagged, even when truncated by an arbitrary cut
   * inside a sealed line.
   *
   * @param {string} text
   *   Prefix text.
   * @param {Array<import('micromark-util-types').Event>} events
   *   Post-processed events for `text`.
   * @param {ReadonlySet<string>} ledger
   *   Normalized definition labels found in `text`.
   * @returns {Array<number>}
   *   Offsets of risky opening brackets, in ascending order.
   */
  function findReferenceRisks(text, events, ledger) {
    const covered = coveredMask(text, events)
    /** @type {Array<number>} */
    const risks = []
    const length = text.length

    for (let open = 0; open < length; open++) {
      if (text.charCodeAt(open) !== 91 /* `[` */ || covered[open]) {
        continue
      }

      const close = matchBracket(text, open)
      if (close === undefined) {
        // Unbalanced bracket in a sealed prefix is literal forever; flag it
        // anyway so the frontier is conservative.
        risks.push(open)
        continue
      }

      const after = close + 1 < length ? text.charCodeAt(close + 1) : -1

      if (after === 40 /* `(` */) {
        // Inline resource attempt: self-contained (or malformed in a sealed
        // line), no definition lookup.
        continue
      }

      if (after === 91 /* `[` */) {
        // Full (`[a][b]`) or collapsed (`[a][]`) reference.
        const secondClose = matchBracket(text, close + 1)
        /** @type {string} */
        let label
        if (secondClose === undefined) {
          risks.push(open)
          continue
        }

        const secondInner = text.slice(close + 2, secondClose)
        label =
          secondInner.length > 0
            ? normalizeIdentifier(secondInner)
            : normalizeIdentifier(text.slice(open + 1, close))

        // An empty label (`[]`, `[][]`) can never match a definition.
        if (label.length > 0 && !ledger.has(label)) {
          risks.push(open)
        }

        open = secondClose
        continue
      }

      // Shortcut reference (`[a]`).
      const label = normalizeIdentifier(text.slice(open + 1, close))
      if (label.length > 0 && !ledger.has(label)) {
        risks.push(open)
      }

      open = close
    }

    return risks
  }

  /**
   * Certify and emit the next safe HTML prefix.
   *
   * The candidate prefix is the received text up to its last blank line; the
   * grammar events refine that to a top-level blank boundary.  If the prefix
   * contains a reference whose definition is not inside it, the frontier is
   * pulled back to the boundary before that block; if nothing new is
   * certifiable, no data is emitted and `end()` flushes the canonical result.
   *
   * @returns {undefined}
   *   Nothing.
   */
  function commit() {
    const text = allText()

    const textualBounds = textualBlankBoundaries(text)
    if (textualBounds.length === 0) {
      return
    }

    const guessEnd = textualBounds[textualBounds.length - 1]
    let prefix = text.slice(0, guessEnd)
    let rendered = renderPrefix(prefix)
    let grammarBounds = topLevelBlankBoundaries(rendered.events)

    if (grammarBounds.length === 0) {
      return
    }

    let boundary = grammarBounds[grammarBounds.length - 1]

    // The last textual blank is inside a spanning construct (fenced code,
    // HTML block, ...): move the cut to the last grammar-safe boundary and
    // re-render that exact prefix.
    if (boundary < prefix.length) {
      prefix = text.slice(0, boundary)
      rendered = renderPrefix(prefix)
      grammarBounds = topLevelBlankBoundaries(rendered.events)
      boundary = grammarBounds[grammarBounds.length - 1]
    }

    if (prefix.length <= committedSourceLength) {
      return
    }

    const ledger = new Set(rendered.defined)
    const risks = findReferenceRisks(prefix, rendered.events, ledger)

    if (risks.length > 0) {
      const firstRisk = risks[0]
      let safeBoundary = committedSourceLength

      for (const offset of grammarBounds) {
        if (offset > firstRisk) {
          break
        }
        if (offset > safeBoundary) {
          safeBoundary = offset
        }
      }

      if (safeBoundary <= committedSourceLength) {
        return
      }

      prefix = text.slice(0, safeBoundary)
      rendered = renderPrefix(prefix)

      const retreatedLedger = new Set(rendered.defined)
      if (
        findReferenceRisks(prefix, rendered.events, retreatedLedger).length > 0
      ) {
        return
      }
    }

    const chunk = flatCopy(rendered.html.slice(emittedLength))

    if (chunk.length > 0) {
      emitter.emit('data', chunk)
      emittedLength += chunk.length
    }

    committedSourceLength = prefix.length
  }

  /**
   * Pipe the processor into a writable stream.
   *
   * Basically `Stream#pipe`, but inlined and simplified to keep the bundled
   * size down.
   * See: <https://github.com/nodejs/node/blob/43a5170/lib/internal/streams/legacy.js#L13>.
   *
   * @template {NodeJS.WritableStream} Stream
   *   Writable stream.
   * @param {Stream} destination
   *   Stream to pipe into.
   * @param {PipeOptions | null | undefined} [options]
   *   Configuration.
   * @returns {Stream}
   *   Destination stream.
   */
  function pipe(destination, options) {
    emitter.on('data', ondata)
    emitter.on('error', onerror)
    emitter.on('end', cleanup)
    emitter.on('close', cleanup)

    // If the `end` option is not supplied, `destination.end()` will be
    // called when the `end` or `close` events are received.
    // @ts-expect-error `_isStdio` is available on `std{err,out}`
    if (!destination._isStdio && (!options || options.end !== false)) {
      emitter.on('end', onend)
    }

    destination.on('error', onerror)
    destination.on('close', cleanup)

    destination.emit('pipe', emitter)

    return destination

    /**
     * End destination stream.
     *
     * @returns {undefined}
     *   Nothing.
     */
    function onend() {
      if (destination.end) {
        destination.end()
      }
    }

    /**
     * Handle data.
     *
     * @param {string} chunk
     *   Data.
     * @returns {undefined}
     *   Nothing.
     */
    function ondata(chunk) {
      if (destination.writable) {
        destination.write(chunk)
      }
    }

    /**
     * Clean listeners.
     *
     * @returns {undefined}
     *   Nothing.
     */
    function cleanup() {
      emitter.removeListener('data', ondata)
      emitter.removeListener('end', onend)
      emitter.removeListener('error', onerror)
      emitter.removeListener('end', cleanup)
      emitter.removeListener('close', cleanup)

      destination.removeListener('error', onerror)
      destination.removeListener('close', cleanup)
    }

    /**
     * Close dangling pipes and handle unheard errors.
     *
     * @param {Error | null | undefined} [error]
     *   Error, if any.
     * @returns {undefined}
     *   Nothing.
     */
    function onerror(error) {
      cleanup()

      if (!emitter.listenerCount('error')) {
        throw error // Unhandled stream error in pipe.
      }
    }
  }
}
