import { Uint8ArrayList } from 'uint8arraylist'
import { MAX_DATA_LENGTH, MAX_LENGTH_LENGTH } from './constants.ts'
import { InvalidDataLengthError, InvalidDataLengthLengthError, InvalidMessageLengthError, UnexpectedEOFError } from './errors.ts'
import { isAsyncIterable } from './utils.ts'
import type { DecoderOptions, LengthDecoderFunction } from './index.ts'
import type { Reader } from 'it-reader'
import type { Source } from 'it-stream-types'

const ReadMode = {
  LENGTH: 0,
  DATA: 1
} as const

// 2 ** (7 * i) for the eight possible varint positions, precomputed so the
// hot varint path never has to call Math.pow
const VARINT_MULTIPLIER = [
  1,
  128,
  16384,
  2097152,
  268435456,
  34359738368,
  4398046511104,
  562949953421312
]

// Returned by the decoder state machine when the buffered bytes cannot make a
// whole message yet. Module level so a "need more data" step never allocates.
const NEED_MORE = Symbol('need more data')

// Initial capacity of the chunk ring. Big enough to hold a whole small
// message delivered one byte at a time without ever growing.
const INITIAL_RING_SIZE = 256

type Chunk = Uint8Array<ArrayBufferLike>
type Frame = Uint8ArrayList<ArrayBufferLike>

/**
 * Streaming frame parser state.
 *
 * Incoming chunks are kept as references in a ring buffer with `head`/`offset`
 * marking the first unconsumed byte, so appending a chunk and consuming a
 * frame are both linear and allocation free - completed frames are the only
 * objects the parser hands out.
 */
class DecodeState {
  private bufs: Array<Chunk | undefined> = new Array<Chunk | undefined>(INITIAL_RING_SIZE)
  private head = 0
  private tail = 0
  private ringSize = 0
  private offset = 0
  private bufferedBytes = 0
  private mode: number = ReadMode.LENGTH
  // incremental varint state, carried across chunks
  private varintValue = 0
  private varintBytes = 0
  private dataLength = 0

  private readonly lengthDecoder?: LengthDecoderFunction
  private readonly maxLengthLength: number
  private readonly maxDataLength: number
  private readonly options?: DecoderOptions

  constructor (options?: DecoderOptions) {
    this.options = options
    this.lengthDecoder = options?.lengthDecoder
    this.maxLengthLength = options?.maxLengthLength ?? MAX_LENGTH_LENGTH
    this.maxDataLength = options?.maxDataLength ?? MAX_DATA_LENGTH
  }

  append (chunk: Uint8ArrayList | Uint8Array): void {
    if (chunk instanceof Uint8Array) {
      if (chunk.byteLength > 0) {
        this.push(chunk)
      }
    } else {
      // flatten lists so the parse loop only ever sees plain Uint8Arrays
      for (const buf of chunk) {
        if (buf.byteLength > 0) {
          this.push(buf)
        }
      }
    }

    this.bufferedBytes += chunk.byteLength
  }

  /**
   * Attempts to parse one complete message. Returns the frame, or NEED_MORE
   * when another chunk has to be pulled from the source first.
   */
  step (): Frame | typeof NEED_MORE {
    while (true) {
      if (this.mode === ReadMode.LENGTH) {
        if (this.lengthDecoder != null) {
          if (this.bufferedBytes === 0) {
            return NEED_MORE
          }

          const view = this.bufferedView()
          let length: number

          try {
            length = this.lengthDecoder(view)
          } catch (err: any) {
            if (err instanceof RangeError) {
              if (this.bufferedBytes > this.maxLengthLength) {
                throw new InvalidDataLengthLengthError('Message length length too long')
              }

              return NEED_MORE
            }

            throw err
          }

          if (length < 0) {
            throw new InvalidMessageLengthError('Invalid message length')
          }

          if (length > this.maxDataLength) {
            throw new InvalidDataLengthError('Message length too long')
          }

          this.advanceBy(this.lengthDecoder.bytes)

          if (this.options?.onLength != null) {
            this.options.onLength(length)
          }

          this.dataLength = length
          this.mode = ReadMode.DATA
        } else {
          while (this.bufferedBytes > 0) {
            if (this.varintBytes >= this.maxLengthLength) {
              throw new InvalidDataLengthLengthError('Message length length too long')
            }

            const byte = this.bufs[this.head]![this.offset]
            this.advanceOne()
            this.varintValue += (byte & 0x7f) * VARINT_MULTIPLIER[this.varintBytes]
            this.varintBytes++

            if ((byte & 0x80) === 0) {
              const length = this.varintValue

              if (length > this.maxDataLength) {
                throw new InvalidDataLengthError('Message length too long')
              }

              if (this.options?.onLength != null) {
                this.options.onLength(length)
              }

              this.dataLength = length
              this.varintValue = 0
              this.varintBytes = 0
              this.mode = ReadMode.DATA
              break
            }
          }

          if (this.mode === ReadMode.LENGTH) {
            // varint still incomplete, wait for the next chunk
            return NEED_MORE
          }
        }
      }

      if (this.bufferedBytes >= this.dataLength) {
        const data = this.takeMessage(this.dataLength)

        if (this.options?.onData != null) {
          this.options.onData(data)
        }

        this.mode = ReadMode.LENGTH
        return data
      }

      return NEED_MORE
    }
  }

  /**
   * Called once the source has ended. Anything short of a frame boundary is
   * an error, including a fully read length prefix whose data never arrived.
   */
  checkEnd (): void {
    if (this.mode === ReadMode.DATA || this.bufferedBytes > 0 || this.varintBytes > 0) {
      throw new UnexpectedEOFError('Unexpected end of input')
    }
  }

  private push (buf: Chunk): void {
    if (this.ringSize === this.bufs.length) {
      // grow the ring, keeping the oldest chunk at index 0
      const grown = new Array<Chunk | undefined>(this.bufs.length * 2)

      for (let i = 0; i < this.ringSize; i++) {
        grown[i] = this.bufs[(this.head + i) % this.bufs.length]
      }

      this.bufs = grown
      this.head = 0
      this.tail = this.ringSize
    }

    this.bufs[this.tail] = buf
    this.tail = (this.tail + 1) % this.bufs.length
    this.ringSize++
  }

  private advanceOne (): void {
    this.bufferedBytes--
    const head = this.bufs[this.head]!

    if (++this.offset === head.byteLength) {
      this.bufs[this.head] = undefined
      this.head = (this.head + 1) % this.bufs.length
      this.offset = 0
      this.ringSize--
    }
  }

  private advanceBy (bytes: number): void {
    this.bufferedBytes -= bytes
    const ring = this.bufs
    const cap = ring.length

    while (bytes > 0) {
      const head = ring[this.head]!
      const available = head.byteLength - this.offset

      if (bytes >= available) {
        bytes -= available
        ring[this.head] = undefined
        this.head = (this.head + 1) % cap
        this.offset = 0
        this.ringSize--
      } else {
        this.offset += bytes
        bytes = 0
      }
    }
  }

  /**
   * Builds an independent Uint8ArrayList view over exactly `length` buffered
   * bytes and advances the read position. The returned list owns its view
   * references, so later appends/consumes can never change its contents.
   */
  private takeMessage (length: number): Frame {
    if (length === 0) {
      return new Uint8ArrayList()
    }

    const ring = this.bufs
    const cap = ring.length
    let i = this.head
    let off = this.offset
    const first = ring[i]!

    // fast path: the whole frame lives inside the head buffer
    if (first.byteLength - off >= length) {
      const view = off === 0 && first.byteLength === length
        ? first
        : first.subarray(off, off + length)
      off += length

      if (off === first.byteLength) {
        ring[i] = undefined
        i = (i + 1) % cap
        off = 0
        this.ringSize--
      }

      this.head = i
      this.offset = off
      this.bufferedBytes -= length

      return new Uint8ArrayList(view)
    }

    // count how many ring entries the frame spans so the view array is
    // allocated exactly once at its final size
    let count = 0
    {
      let j = i
      let o = off
      let remaining = length

      while (remaining > 0) {
        const available = ring[j]!.byteLength - o
        count++

        if (available <= remaining) {
          remaining -= available
          j = (j + 1) % cap
          o = 0
        } else {
          remaining = 0
        }
      }
    }

    // A frame scattered across many tiny chunks would need a view array with
    // one pointer per chunk - copying it into one contiguous buffer allocates
    // less heap when the pointer array (8 bytes per entry) would cost more
    // than the data bytes themselves.
    if (count * 8 > length) {
      const out = new Uint8Array(length)
      let remaining = length
      let written = 0

      while (remaining > 0) {
        const buf = ring[i]!
        const available = buf.byteLength - off

        if (available <= remaining) {
          out.set(off === 0 ? buf : buf.subarray(off), written)
          written += available
          remaining -= available
          ring[i] = undefined
          i = (i + 1) % cap
          off = 0
          this.ringSize--
        } else {
          out.set(buf.subarray(off, off + remaining), written)
          written += remaining
          off += remaining
          remaining = 0
        }
      }

      this.head = i
      this.offset = off
      this.bufferedBytes -= length

      return new Uint8ArrayList(out)
    }

    const views = new Array<Chunk>(count)
    let remaining = length
    let k = 0

    while (remaining > 0) {
      const buf = ring[i]!
      const available = buf.byteLength - off

      if (available <= remaining) {
        views[k++] = off === 0 ? buf : buf.subarray(off)
        remaining -= available
        ring[i] = undefined
        i = (i + 1) % cap
        off = 0
        this.ringSize--
      } else {
        views[k++] = buf.subarray(off, off + remaining)
        off += remaining
        remaining = 0
      }
    }

    this.head = i
    this.offset = off
    this.bufferedBytes -= length

    return Uint8ArrayList.fromUint8Arrays(views, length)
  }

  private bufferedView (): Frame {
    const views = new Array<Chunk>(this.ringSize)

    for (let k = 0; k < this.ringSize; k++) {
      const buf = this.bufs[(this.head + k) % this.bufs.length]!
      views[k] = k === 0 && this.offset > 0 ? buf.subarray(this.offset) : buf
    }

    return Uint8ArrayList.fromUint8Arrays(views, this.bufferedBytes)
  }
}

export function decode <T extends ArrayBufferLike = ArrayBufferLike> (source: Iterable<Uint8ArrayList<T> | Uint8Array<T>>, options?: DecoderOptions): Generator<Uint8ArrayList<T>, void, unknown>
export function decode <T extends ArrayBufferLike = ArrayBufferLike> (source: Source<Uint8ArrayList<T> | Uint8Array<T>>, options?: DecoderOptions): AsyncGenerator<Uint8ArrayList<T>, void, unknown>
export function decode <T extends ArrayBufferLike = ArrayBufferLike> (source: Source<Uint8ArrayList<T> | Uint8Array<T>>, options?: DecoderOptions): Generator<Uint8ArrayList<T>, void, unknown> | AsyncGenerator<Uint8ArrayList<T>, void, unknown> {
  if (isAsyncIterable(source)) {
    return (async function * () {
      const state = new DecodeState(options)

      for await (const chunk of source) {
        state.append(chunk as Uint8ArrayList | Uint8Array)

        while (true) {
          const frame = state.step()

          if (frame === NEED_MORE) {
            break
          }

          yield frame as Uint8ArrayList<T>
        }
      }

      state.checkEnd()
    })()
  }

  return (function * () {
    const state = new DecodeState(options)

    for (const chunk of source) {
      state.append(chunk as Uint8ArrayList | Uint8Array)

      while (true) {
        const frame = state.step()

        if (frame === NEED_MORE) {
          break
        }

        yield frame as Uint8ArrayList<T>
      }
    }

    state.checkEnd()
  })()
}

decode.fromReader = (reader: Reader, options?: DecoderOptions) => {
  let byteLength = 1 // Read single byte chunks until the length is known

  const varByteSource = (async function * () {
    while (true) {
      try {
        const { done, value } = await reader.next(byteLength)

        if (done === true) {
          return
        }

        if (value != null) {
          yield value
        }
      } catch (err: any) {
        if (err.code === 'ERR_UNDER_READ') {
          // let the decoder surface this as ERR_UNEXPECTED_EOF based on the
          // state of the half-read frame
          return
        }
        throw err
      } finally {
        // Reset the byteLength so we continue to check for varints
        byteLength = 1
      }
    }
  }())

  /**
   * Once the length has been parsed, read chunk for that length
   */
  const onLength = (l: number): void => { byteLength = l }
  return decode(varByteSource, {
    ...(options ?? {}),
    onLength
  })
}
