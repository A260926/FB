import {createParser} from './parse.ts'
import type {EventSourceMessage, EventSourceParser} from './types.ts'

/**
 * Options for the EventSourceParserStream.
 *
 * @public
 */
export interface StreamOptions {
  /**
   * Callback for an `id` field when a blank line ends an event block.
   *
   * Called once with the last valid `id` value in the block, whether or not the block contains a
   * `data` field. When the block produces an event, `onId` is called before the event is enqueued.
   * An empty `id` field is reported as an empty string. An `id` field containing U+0000 is ignored.
   *
   * @param id - The value of the last valid `id` field in the block
   */
  onId?: ((id: string) => void) | undefined

  /**
   * Behavior when a parsing error occurs.
   *
   * - A custom function can be provided to handle the error.
   * - `'terminate'` will error the stream and stop parsing.
   * - Any other value will ignore the error and continue parsing.
   *
   * @defaultValue `undefined`
   */
  onError?: ('terminate' | ((error: Error) => void)) | undefined

  /**
   * Callback for when a reconnection interval is sent from the server.
   *
   * @param retry - The number of milliseconds to wait before reconnecting.
   */
  onRetry?: ((retry: number) => void) | undefined

  /**
   * Callback for when a comment is encountered in the stream.
   *
   * @param comment - The comment encountered in the stream.
   */
  onComment?: ((comment: string) => void) | undefined

  /**
   * Maximum number of characters the parser is allowed to buffer across calls to `feed()`.
   *
   * When the limit is exceeded, the stream is always errored (regardless of the `onError`
   * setting) since the underlying parser is unrecoverable without a `reset()`.
   *
   * @defaultValue `undefined` (unbounded)
   */
  maxBufferSize?: number | undefined
}

/**
 * A TransformStream that ingests a stream of strings or UTF-8 encoded bytes and produces a stream
 * of `EventSourceMessage`. Byte chunks are decoded as UTF-8, so a fetch response body can be piped
 * in directly without a `TextDecoderStream` in front.
 *
 * @example Basic usage
 * ```
 * const eventStream =
 *   response.body
 *     .pipeThrough(new TextDecoderStream())
 *     .pipeThrough(new EventSourceParserStream())
 * ```
 *
 * @example Piping raw bytes
 * ```
 * const eventStream = response.body.pipeThrough(new EventSourceParserStream())
 * ```
 *
 * @example Terminate stream on parsing errors
 * ```
 * const eventStream =
 *  response.body
 *   .pipeThrough(new TextDecoderStream())
 *   .pipeThrough(new EventSourceParserStream({onError: 'terminate'}))
 * ```
 *
 * @public
 */
export class EventSourceParserStream extends TransformStream<
  string | Uint8Array,
  EventSourceMessage
> {
  constructor({onError, onRetry, onComment, onId, maxBufferSize}: StreamOptions = {}) {
    let parser!: EventSourceParser
    // `stream: true` keeps a partial multi-byte UTF-8 sequence buffered inside the
    // decoder until the rest of it arrives. Decoding each byte chunk independently
    // would emit U+FFFD for a character split across chunks.
    const decoder = new TextDecoder()
    // Whether the previous transformed chunk was bytes. Decoder state must only be
    // flushed when a string follows a partial byte sequence, or between byte chunks
    // at the end of the stream.
    let inByteMode = false

    super({
      start(controller) {
        parser = createParser({
          onEvent: (event) => {
            controller.enqueue(event)
          },
          onError(error) {
            if (typeof onError === 'function') {
              onError(error)
            }

            // `max-buffer-size-exceeded` is fatal — the parser is unusable until
            // `reset()`, which the stream wrapper has no way to call. Always
            // terminate the stream in that case so consumers see the meaningful
            // `ParseError` instead of an opaque "cannot feed terminated parser"
            // throw from the next chunk.
            if (onError === 'terminate' || error.type === 'max-buffer-size-exceeded') {
              controller.error(error)
            }

            // Ignore by default
          },
          onRetry,
          onComment,
          onId,
          maxBufferSize,
        })
      },
      transform(chunk) {
        if (typeof chunk === 'string') {
          if (inByteMode) {
            // Flush what the decoder buffered before switching to text. Stray bytes
            // are decoded with replacement, so a lone partial sequence still yields
            // text rather than being silently dropped.
            const buffered = decoder.decode()
            inByteMode = false
            parser.feed(buffered)
          }
          parser.feed(chunk)
          return
        }

        inByteMode = true
        parser.feed(decoder.decode(chunk, {stream: true}))
      },
      flush() {
        if (inByteMode) {
          parser.feed(decoder.decode())
        }
      },
    })
  }
}

export {type ErrorType, ParseError} from './errors.ts'
export type {EventSourceMessage} from './types.ts'
