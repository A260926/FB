'use strict';

const { Writable } = require('stream');

const MessageStream = require('./message-stream');
const PerMessageDeflate = require('./permessage-deflate');
const {
  BINARY_TYPES,
  EMPTY_BUFFER,
  kStatusCode,
  kWebSocket
} = require('./constants');
const { concat, toArrayBuffer, unmask } = require('./buffer-util');
const { isValidStatusCode, isValidUTF8 } = require('./validation');

const FastBuffer = Buffer[Symbol.species];

const GET_INFO = 0;
const GET_PAYLOAD_LENGTH_16 = 1;
const GET_PAYLOAD_LENGTH_64 = 2;
const GET_MASK = 3;
const GET_DATA = 4;
const INFLATING = 5;
const DEFER_EVENT = 6;

//
// The trailer that terminates a compressed message, see RFC 7692 section 7.2.
//
const TRAILER = Buffer.from([0x00, 0x00, 0xff, 0xff]);

/**
 * HyBi Receiver implementation.
 *
 * @extends Writable
 */
class Receiver extends Writable {
  /**
   * Creates a Receiver instance.
   *
   * @param {Object} [options] Options object
   * @param {Boolean} [options.allowSynchronousEvents=true] Specifies whether
   *     any of the `'message'`, `'ping'`, and `'pong'` events can be emitted
   *     multiple times in the same tick
   * @param {String} [options.binaryType=nodebuffer] The type for binary data
   * @param {Object} [options.extensions] An object containing the negotiated
   *     extensions
   * @param {Boolean} [options.isServer=false] Specifies whether to operate in
   *     client or server mode
   * @param {Number} [options.maxBufferedChunks=0] The maximum number of
   *     buffered data chunks
   * @param {Number} [options.maxFragments=0] The maximum number of message
   *     fragments
   * @param {Number} [options.maxPayload=0] The maximum allowed message length
   * @param {Boolean} [options.skipUTF8Validation=false] Specifies whether or
   *     not to skip UTF-8 validation for text and close messages
   */
  constructor(options = {}) {
    super();

    this._allowSynchronousEvents =
      options.allowSynchronousEvents !== undefined
        ? options.allowSynchronousEvents
        : true;
    this._binaryType = options.binaryType || BINARY_TYPES[0];
    this._extensions = options.extensions || {};
    this._isServer = !!options.isServer;
    this._maxBufferedChunks = options.maxBufferedChunks | 0;
    this._maxFragments = options.maxFragments | 0;
    this._maxPayload = options.maxPayload | 0;
    this._skipUTF8Validation = !!options.skipUTF8Validation;
    this[kWebSocket] = undefined;

    this._bufferedBytes = 0;
    this._buffers = [];

    this._compressed = false;
    this._payloadLength = 0;
    this._mask = undefined;
    this._fragmented = 0;
    this._masked = false;
    this._fin = false;
    this._opcode = 0;

    this._totalPayloadLength = 0;
    this._messageLength = 0;
    this._numFragments = 0;
    this._fragments = [];

    this._errored = false;
    this._aborted = false;
    this._connectionEnded = false;
    this._loop = false;
    this._state = GET_INFO;

    //
    // The binary message stream currently being delivered and the callback of
    // the `Writable` write that is waiting for it to be consumed.
    //
    this._messageStream = null;
    this._messageStreamCallback = null;
    this._streamBlocked = false;
    this._blockedStream = null;

    //
    // The stream of the message most recently delivered to the application. It
    // is used to detect that the application destroyed it before reading to
    // the end, which aborts the connection.
    //
    this._currentStream = null;

    //
    // Set while parsing the first frame of a binary message, before its opcode
    // is remapped from a continuation opcode, and whether the current frame
    // has already been counted against `maxFragments`.
    //
    this._streamMessageStart = false;
    this._streamFrameCounted = false;

    //
    // Streaming decompression state. The inflater is lazily created and kept
    // across messages, exactly like the one used by the whole-message path.
    //
    this._inflateStream = null;
    this._inflatePending = [];
    this._inflatePaused = false;
    this._inflateFlushing = false;
    this._inflateFlushDone = false;
    this._inflateCallback = null;
    this._inflateError = null;
    this._trailerWritten = false;

    //
    // Mask key bookkeeping. The key may arrive byte by byte and its phase is
    // preserved across input chunks and fragments of the same frame.
    //
    this._maskBytes = [];
    this._maskOffset = 0;
  }

  /**
   * Implements `Writable.prototype._write()`.
   *
   * @param {Buffer} chunk The chunk of data to write
   * @param {String} encoding The character encoding of `chunk`
   * @param {Function} cb Callback
   * @private
   */
  _write(chunk, encoding, cb) {
    if (this._connectionEnded || this._aborted) return cb();
    if (this._opcode === 0x08 && this._state == GET_INFO) return cb();

    if (
      this._maxBufferedChunks > 0 &&
      this._buffers.length >= this._maxBufferedChunks
    ) {
      const error = this.createError(
        RangeError,
        'Too many buffered chunks',
        false,
        1008,
        'WS_ERR_TOO_MANY_BUFFERED_PARTS'
      );

      this._failMessageStream(error);
      cb(error);
      return;
    }

    this._bufferedBytes += chunk.length;
    this._buffers.push(chunk);

    this.startLoop((err) => {
      if (err) this._failMessageStream(err);
      cb(err);
    });
  }

  /**
   * Implements `Writable.prototype._final()`.
   *
   * @param {Function} callback Callback
   * @private
   */
  _final(callback) {
    if (
      this._messageStream !== null &&
      !this._messageStream._finished &&
      !this._isMessageComplete()
    ) {
      this._failMessageStream(
        this.createError(
          Error,
          'Connection closed before the message was completed',
          false,
          1006,
          'WS_ERR_CONNECTION_CLOSED'
        )
      );
    }

    callback();
  }

  /**
   * Tells whether the message being received is complete, even if the parser
   * is blocked by the message stream before it could end it.
   *
   * @return {Boolean} `true` if every byte of the message was received
   * @private
   */
  _isMessageComplete() {
    if (!this._fin || this._payloadLength !== 0) return false;

    if (this._compressed) {
      return (
        this._inflateStream === null ||
        (this._inflateFlushDone && this._inflateError === null)
      );
    }

    return true;
  }

  /**
   * Ends the receiver and fails a message stream that is still waiting for
   * input, so that closing the connection never leaves it hanging.
   *
   * @param {*} [chunk] Chunk to write before ending
   * @param {*} [encoding] Encoding of `chunk`
   * @param {Function} [cb] Callback
   * @return {this} The receiver
   * @private
   */
  end(chunk, encoding, cb) {
    this._connectionEnded = true;

    //
    // A message stream may be blocking the write callback.
    //
    if (this._messageStreamCallback !== null) {
      const stream = this._messageStream;

      if (stream !== null && !stream._finished && this._isMessageComplete()) {
        //
        // Every byte of the message was received; the parser only stopped
        // before it could end the stream. Leave the write blocked so the
        // application can still read the remaining bytes. Reading them ends
        // the stream and releases the write, see `_readMessageStream()`.
        //
        return super.end(chunk, encoding, cb);
      }

      const callback = this._messageStreamCallback;

      this._messageStreamCallback = null;
      this._streamBlocked = false;
      this._blockedStream = null;
      this._loop = false;

      if (stream !== null && !stream._finished) {
        this._failMessageStream(
          this.createError(
            Error,
            'Connection closed before the message was completed',
            false,
            1006,
            'WS_ERR_CONNECTION_CLOSED'
          )
        );
      }

      callback();
    }

    return super.end(chunk, encoding, cb);
  }

  /**
   * Consumes `n` bytes from the buffered data.
   *
   * @param {Number} n The number of bytes to consume
   * @return {Buffer} The consumed bytes
   * @private
   */
  consume(n) {
    this._bufferedBytes -= n;

    if (n === this._buffers[0].length) return this._buffers.shift();

    if (n < this._buffers[0].length) {
      const buf = this._buffers[0];
      this._buffers[0] = new FastBuffer(
        buf.buffer,
        buf.byteOffset + n,
        buf.length - n
      );

      return new FastBuffer(buf.buffer, buf.byteOffset, n);
    }

    const dst = Buffer.allocUnsafe(n);

    do {
      const buf = this._buffers[0];
      const offset = dst.length - n;

      if (n >= buf.length) {
        dst.set(this._buffers.shift(), offset);
      } else {
        dst.set(new Uint8Array(buf.buffer, buf.byteOffset, n), offset);
        this._buffers[0] = new FastBuffer(
          buf.buffer,
          buf.byteOffset + n,
          buf.length - n
        );
      }

      n -= buf.length;
    } while (n > 0);

    return dst;
  }

  /**
   * Starts the parsing loop.
   *
   * @param {Function} cb Callback
   * @private
   */
  startLoop(cb) {
    this._loop = true;

    try {
      do {
        switch (this._state) {
          case GET_INFO:
            this.getInfo(cb);
            break;
          case GET_PAYLOAD_LENGTH_16:
            this.getPayloadLength16(cb);
            break;
          case GET_PAYLOAD_LENGTH_64:
            this.getPayloadLength64(cb);
            break;
          case GET_MASK:
            this.getMask();
            break;
          case GET_DATA:
            this.getData(cb);
            break;
          case INFLATING:
          case DEFER_EVENT:
            this._loop = false;
            return;
        }
      } while (this._loop);
    } catch (err) {
      //
      // The application threw while its message stream was being pushed, so
      // the connection is aborted.
      //
      this._onMessageStreamAborted(err);
      return;
    }

    if (this._errored) return;
    if (this._messageStreamCallback !== null) return;
    if (this._state === INFLATING || this._state === DEFER_EVENT) return;
    if (this._inflateFlushing) return;

    cb();
  }

  /**
   * Reads the first two bytes of a frame.
   *
   * @param {Function} cb Callback
   * @private
   */
  getInfo(cb) {
    if (this._bufferedBytes < 2) {
      this._loop = false;
      return;
    }

    let buf = this._buffers[0];

    if (buf.length > 2) {
      //
      // Only advance `this._buffers[0]` by 2 bytes. The first 2 bytes can
      // be read directly from `buf` without allocating another buffer via
      // `this.consume(2)`.
      //
      this._bufferedBytes -= 2;
      this._buffers[0] = new FastBuffer(
        buf.buffer,
        buf.byteOffset + 2,
        buf.length - 2
      );
    } else {
      buf = this.consume(2);
    }

    if ((buf[0] & 0x30) !== 0x00) {
      const error = this.createError(
        RangeError,
        'RSV2 and RSV3 must be clear',
        true,
        1002,
        'WS_ERR_UNEXPECTED_RSV_2_3'
      );

      cb(error);
      return;
    }

    const compressed = (buf[0] & 0x40) === 0x40;

    if (compressed && !this._extensions[PerMessageDeflate.extensionName]) {
      const error = this.createError(
        RangeError,
        'RSV1 must be clear',
        true,
        1002,
        'WS_ERR_UNEXPECTED_RSV_1'
      );

      cb(error);
      return;
    }

    this._fin = (buf[0] & 0x80) === 0x80;
    this._opcode = buf[0] & 0x0f;
    this._payloadLength = buf[1] & 0x7f;

    //
    // Continuation frames have opcode 0 and are remapped to the opcode of the
    // message below, so whether this frame starts a binary message must be
    // recorded before that happens.
    //
    this._streamMessageStart =
      this._opcode === 0x02 && !this._fragmented;

    if (this._opcode === 0x00) {
      if (compressed) {
        const error = this.createError(
          RangeError,
          'RSV1 must be clear',
          true,
          1002,
          'WS_ERR_UNEXPECTED_RSV_1'
        );

        cb(error);
        return;
      }

      if (!this._fragmented) {
        const error = this.createError(
          RangeError,
          'invalid opcode 0',
          true,
          1002,
          'WS_ERR_INVALID_OPCODE'
        );

        cb(error);
        return;
      }

      this._opcode = this._fragmented;
    } else if (this._opcode === 0x01 || this._opcode === 0x02) {
      if (this._fragmented) {
        const error = this.createError(
          RangeError,
          `invalid opcode ${this._opcode}`,
          true,
          1002,
          'WS_ERR_INVALID_OPCODE'
        );

        cb(error);
        return;
      }

      this._compressed = compressed;
    } else if (this._opcode > 0x07 && this._opcode < 0x0b) {
      if (!this._fin) {
        const error = this.createError(
          RangeError,
          'FIN must be set',
          true,
          1002,
          'WS_ERR_EXPECTED_FIN'
        );

        cb(error);
        return;
      }

      if (compressed) {
        const error = this.createError(
          RangeError,
          'RSV1 must be clear',
          true,
          1002,
          'WS_ERR_UNEXPECTED_RSV_1'
        );

        cb(error);
        return;
      }

      if (
        this._payloadLength > 0x7d ||
        (this._opcode === 0x08 && this._payloadLength === 1)
      ) {
        const error = this.createError(
          RangeError,
          `invalid payload length ${this._payloadLength}`,
          true,
          1002,
          'WS_ERR_INVALID_CONTROL_PAYLOAD_LENGTH'
        );

        cb(error);
        return;
      }
    } else {
      const error = this.createError(
        RangeError,
        `invalid opcode ${this._opcode}`,
        true,
        1002,
        'WS_ERR_INVALID_OPCODE'
      );

      cb(error);
      return;
    }

    if (!this._fin && !this._fragmented) this._fragmented = this._opcode;
    this._masked = (buf[1] & 0x80) === 0x80;

    if (this._isServer) {
      if (!this._masked) {
        const error = this.createError(
          RangeError,
          'MASK must be set',
          true,
          1002,
          'WS_ERR_EXPECTED_MASK'
        );

        cb(error);
        return;
      }
    } else if (this._masked) {
      const error = this.createError(
        RangeError,
        'MASK must be clear',
        true,
        1002,
        'WS_ERR_UNEXPECTED_MASK'
      );

      cb(error);
      return;
    }

    if (this._payloadLength === 126) this._state = GET_PAYLOAD_LENGTH_16;
    else if (this._payloadLength === 127) this._state = GET_PAYLOAD_LENGTH_64;
    else this.haveLength(cb);

    //
    // With the `stream` binary type a new stream is created for the first
    // frame of every binary message, before a single payload byte is
    // available to the application, even if the payload length is still
    // being read.
    //
    if (
      this._binaryType === 'stream' &&
      this._streamMessageStart === true &&
      this._messageStream === null &&
      !this._errored
    ) {
      this._maskBytes = [];
      this._maskOffset = 0;
      this._trailerWritten = false;
      this.createMessageStream();
    }

    this._streamMessageStart = false;
  }

  /**
   * Gets extended payload length (7+16).
   *
   * @param {Function} cb Callback
   * @private
   */
  getPayloadLength16(cb) {
    if (this._bufferedBytes < 2) {
      this._loop = false;
      return;
    }

    this._payloadLength = this.consume(2).readUInt16BE(0);
    this.haveLength(cb);
  }

  /**
   * Gets extended payload length (7+64).
   *
   * @param {Function} cb Callback
   * @private
   */
  getPayloadLength64(cb) {
    if (this._bufferedBytes < 8) {
      this._loop = false;
      return;
    }

    const buf = this.consume(8);
    const num = buf.readUInt32BE(0);

    //
    // The maximum safe integer in JavaScript is 2^53 - 1. An error is returned
    // if payload length is greater than this number.
    //
    if (num > Math.pow(2, 53 - 32) - 1) {
      const error = this.createError(
        RangeError,
        'Unsupported WebSocket frame: payload length > 2^53 - 1',
        false,
        1009,
        'WS_ERR_UNSUPPORTED_DATA_PAYLOAD_LENGTH'
      );

      cb(error);
      return;
    }

    this._payloadLength = num * Math.pow(2, 32) + buf.readUInt32BE(4);
    this.haveLength(cb);
  }

  /**
   * Payload length has been read.
   *
   * @param {Function} cb Callback
   * @private
   */
  haveLength(cb) {
    if (this._payloadLength && this._opcode < 0x08) {
      this._totalPayloadLength += this._payloadLength;
      if (this._totalPayloadLength > this._maxPayload && this._maxPayload > 0) {
        const error = this.createError(
          RangeError,
          'Max payload size exceeded',
          false,
          1009,
          'WS_ERR_UNSUPPORTED_MESSAGE_LENGTH'
        );

        cb(error);
        return;
      }
    }

    //
    // The fragment counter advances once per frame, not once per invocation of
    // the payload handler, which can be resumed after backpressure.
    //
    this._streamFrameCounted = false;

    if (this._masked) this._state = GET_MASK;
    else this._state = GET_DATA;
  }

  /**
   * Reads mask bytes.
   *
   * @private
   */
  getMask() {
    if (this._messageStream === null) {
      if (this._bufferedBytes < 4) {
        this._loop = false;
        return;
      }

      this._mask = this.consume(4);
      this._state = GET_DATA;
      return;
    }

    //
    // The mask key of a frame is always four bytes, even for an empty payload.
    // It may arrive split across input chunks, so the bytes received so far
    // are kept until the key is complete. The mask phase never restarts in the
    // middle of a key.
    //
    while (this._maskBytes.length < 4) {
      if (this._bufferedBytes === 0) {
        this._loop = false;
        return;
      }

      this._maskBytes.push(this._buffers[0][0]);
      this.consume(1);
    }

    this._mask = Buffer.from(this._maskBytes);
    this._maskBytes = [];
    this._maskOffset = 0;
    this._state = GET_DATA;
  }

  /**
   * Reads data bytes.
   *
   * @param {Function} cb Callback
   * @private
   */
  getData(cb) {
    if (this._messageStream !== null && this._opcode === 0x02) {
      this.streamData(cb);
      return;
    }

    let data = EMPTY_BUFFER;

    if (this._payloadLength) {
      if (this._bufferedBytes < this._payloadLength) {
        this._loop = false;
        return;
      }

      data = this.consume(this._payloadLength);

      if (
        this._masked &&
        (this._mask[0] | this._mask[1] | this._mask[2] | this._mask[3]) !== 0
      ) {
        unmask(data, this._mask);
      }
    }

    //
    // The mask is a view into the buffer the stream delivered, which is commonly
    // 64 KiB, and it is not needed once the payload above has been unmasked.
    // Leaving it set would pin that whole buffer until the next frame arrives,
    // which on an idle connection can be indefinitely.
    //
    this._mask = undefined;

    if (this._opcode > 0x07) {
      this.controlMessage(data, cb);
      return;
    }

    if (this._maxFragments > 0 && ++this._numFragments > this._maxFragments) {
      const error = this.createError(
        RangeError,
        'Too many message fragments',
        false,
        1008,
        'WS_ERR_TOO_MANY_BUFFERED_PARTS'
      );

      cb(error);
      return;
    }

    if (this._compressed) {
      this._state = INFLATING;
      this.decompress(data, cb);
      return;
    }

    if (data.length) {
      //
      // This message is not compressed so its length is the sum of the payload
      // length of all fragments.
      //
      this._messageLength = this._totalPayloadLength;
      this._fragments.push(data);
    }

    this.dataMessage(cb);
  }

  /**
   * Handles the payload of a binary message delivered as a stream.
   *
   * @param {Function} cb Callback
   * @private
   */
  streamData(cb) {
    if (!this._streamFrameCounted) {
      this._streamFrameCounted = true;

      if (
        this._maxFragments > 0 &&
        ++this._numFragments > this._maxFragments
      ) {
        const error = this.createError(
          RangeError,
          'Too many message fragments',
          false,
          1008,
          'WS_ERR_TOO_MANY_BUFFERED_PARTS'
        );

        cb(error);
        return;
      }
    }

    if (this._compressed) {
      this.streamCompressedData(cb);
      return;
    }

    if (this._payloadLength === 0) {
      this._mask = undefined;
      this.streamMessageEnd(cb);
      return;
    }

    this.streamUncompressedData(cb);
  }

  /**
   * Takes the received prefix of the payload from the buffered input.
   *
   * @return {Buffer} The bytes available, never longer than the payload
   * @private
   */
  takeBufferedPayload() {
    const buf = this._buffers[0];
    const length = Math.min(buf.length, this._payloadLength);

    this._payloadLength -= length;
    this.consume(length);

    if (length === buf.length) return buf;

    //
    // The returned buffer is a view into the input chunk, which may be a view
    // of a larger pool or still contain bytes of the following frame. It is
    // copied before it is modified in place, see `unmaskStreamChunk()`.
    //
    return new FastBuffer(buf.buffer, buf.byteOffset, length);
  }

  /**
   * Unmasks a chunk of a streamed payload.
   *
   * @param {Buffer} chunk The chunk to unmask
   * @param {Boolean} partial Whether the chunk is only a part of the input
   *     buffer it came from
   * @return {Buffer} The unmasked chunk
   * @private
   */
  unmaskStreamChunk(chunk, partial) {
    if (
      !this._masked ||
      (this._mask[0] | this._mask[1] | this._mask[2] | this._mask[3]) === 0
    ) {
      return chunk;
    }

    //
    // The mask key applies starting at the phase reached by the previous
    // chunks of the payload, not at the beginning of each input chunk.
    //
    const offset = this._maskOffset & 3;
    const mask = Buffer.from([
      this._mask[offset],
      this._mask[(offset + 1) & 3],
      this._mask[(offset + 2) & 3],
      this._mask[(offset + 3) & 3]
    ]);

    if (
      partial ||
      chunk.byteLength !== chunk.buffer.byteLength ||
      chunk.byteOffset !== 0
    ) {
      const copy = new FastBuffer(chunk.length);

      copy.set(chunk);
      chunk = copy;
    }

    unmask(chunk, mask);
    this._maskOffset = (offset + chunk.length) & 3;

    return chunk;
  }

  /**
   * Delivers the received prefix of an uncompressed payload to the message
   * stream.
   *
   * @param {Function} cb Callback
   * @private
   */
  streamUncompressedData(cb) {
    while (this._payloadLength > 0) {
      if (this._bufferedBytes === 0) {
        this._loop = false;
        return;
      }

      const buf = this._buffers[0];
      const length = Math.min(buf.length, this._payloadLength);
      const chunk = this.takeBufferedPayload();
      const data = this.unmaskStreamChunk(chunk, length !== buf.length);

      if (!this.pushMessageStream(data, cb)) return;
    }

    this._mask = undefined;
    this.streamMessageEnd(cb);
  }

  /**
   * Handles the payload of a compressed binary message delivered as a stream.
   *
   * @param {Function} cb Callback
   * @private
   */
  streamCompressedData(cb) {
    const perMessageDeflate = this._extensions[PerMessageDeflate.extensionName];

    this._inflateStreamStart(perMessageDeflate);
    this._inflateCallback = cb;

    //
    // Write the compressed bytes that have arrived instead of waiting for the
    // whole frame. zlib emits output incrementally, so the application can
    // read a decompressed prefix before the frame is complete.
    //
    while (this._payloadLength > 0) {
      if (this._bufferedBytes === 0) {
        this._loop = false;
        return;
      }

      const buf = this._buffers[0];
      const length = Math.min(buf.length, this._payloadLength);
      const chunk = this.takeBufferedPayload();
      const writable = this._inflateStream.write(
        this.unmaskStreamChunk(chunk, length !== buf.length)
      );

      if (!writable) {
        //
        // The writable side of the inflater is full. Stop consuming the input
        // and resume when it drains; the unconsumed bytes stay in the receiver
        // buffers.
        //
        this._state = GET_DATA;
        this._loop = false;

        this._inflateStream.once('drain', () => {
          if (this._aborted) return;

          this.startLoop(cb);
        });
        return;
      }
    }

    this._mask = undefined;

    if (this._fin && !this._trailerWritten) {
      this._trailerWritten = true;
      this._inflateStream.write(TRAILER);
    }

    this._inflateFlushing = true;
    this._inflateFlushDone = false;

    //
    // Stop the parsing loop until the inflater has flushed what was written,
    // otherwise the loop would handle the same payload again.
    //
    this._state = INFLATING;
    this._loop = false;

    this._inflateStream.flush(() => {
      this._inflateFlushing = false;
      this._inflateFlushDone = true;
      this._continueInflate(cb);
    });
  }

  /**
   * Creates the inflater used by the streaming path lazily and attaches its
   * event listeners.
   *
   * @param {PerMessageDeflate} perMessageDeflate The extension
   * @private
   */
  _inflateStreamStart(perMessageDeflate) {
    if (this._inflateStream !== null) return;

    const stream = perMessageDeflate.createInflateStream();

    this._inflateStream = stream;
    this._inflatePending = [];
    this._inflatePaused = false;
    this._inflateError = null;
    this._inflateFlushing = false;
    this._inflateFlushDone = false;

    const onData = (chunk) => {
      //
      // The message may have ended already, for example when the application
      // reads the remaining bytes of a complete message after the connection
      // was closed. Any straggler output of the inflater is ignored.
      //
      if (this._messageStream === null) return;

      this._messageLength += chunk.length;

      if (this._inflatePaused) {
        //
        // zlib can emit a few chunks after `pause()` while the output of the
        // current flush is being drained. Keep them in order; they are
        // delivered before the inflater is resumed.
        //
        this._inflatePending.push(chunk);
        return;
      }

      if (this._maxPayload > 0 && this._messageLength > this._maxPayload) {
        //
        // The limit applies to the length of the whole decompressed message,
        // not to the length of a chunk or of a fragment.
        //
        this._inflateError = this.createError(
          RangeError,
          'Max payload size exceeded',
          false,
          1009,
          'WS_ERR_UNSUPPORTED_MESSAGE_LENGTH'
        );

        //
        // Stop delivering the output. `close()` is used instead of `reset()`
        // because the latter prevents the pending `flush()` callback from
        // running when it is called from a `'data'` listener.
        //
        stream.removeListener('data', onData);
        stream.close();
        return;
      }

      if (!this.pushMessageStream(chunk, this._inflateCallback)) {
        //
        // The message stream is full. Pause the inflater so that its output
        // stays in its internal buffer instead of being accumulated here.
        //
        this._inflatePaused = true;
        stream.pause();
      }
    };

    stream.on('data', onData);

    stream.on('error', (err) => {
      err[kStatusCode] = 1007;

      //
      // Do not overwrite an error that was already detected, for example the
      // max payload size error that caused the inflater to be closed.
      //
      if (this._inflateError === null) this._inflateError = err;

      //
      // zlib does not invoke the pending `flush()` callback when its stream
      // fails, so complete the current write here.
      //
      if (this._inflateFlushing) {
        this._inflateFlushing = false;
        this._inflateFlushDone = true;
        this._continueInflate(this._inflateCallback);
      }
    });
  }

  /**
   * Continues once the streaming inflater has flushed its output.
   *
   * @param {Function} cb The callback of the current write
   * @private
   */
  _continueInflate(cb) {
    const error = this._inflateError;

    if (error !== null) {
      this._inflateError = null;
      this._inflateCallback = null;
      cb(error);
      return;
    }

    if (this._inflatePaused || this._streamBlocked) {
      //
      // The message stream is full. Delivery resumes when it is read, see
      // `MessageStream#_read()`.
      //
      this._state = INFLATING;
      this._loop = false;
      return;
    }

    this._inflateCallback = null;
    this.streamMessageEnd(cb);
    this.startLoop(cb);
  }

  /**
   * Resumes a streaming inflater whose output was blocked by a full message
   * stream, then continues the parsing loop.
   *
   * @param {Function} cb Callback
   * @private
   */
  _resumeInflateStream(cb) {
    this._inflatePaused = false;

    const pending = this._inflatePending;

    this._inflatePending = [];

    for (let i = 0; i < pending.length; i++) {
      if (!this.pushMessageStream(pending[i], cb)) {
        this._inflatePaused = true;
        this._inflatePending = pending.slice(i + 1);
        this._inflateStream.pause();
        return;
      }
    }

    this._inflateStream.resume();

    if (!this._inflateFlushDone) return;

    this._finishInflateResume(cb);
  }

  /**
   * Ends the message once the inflater has emitted all of its output after
   * being resumed. zlib can still hold decompressed bytes when it has been
   * paused by backpressure, and they must be delivered before the message
   * stream ends.
   *
   * @param {Function} cb Callback
   * @private
   */
  _finishInflateResume(cb) {
    if (this._inflatePaused) return;

    if (this._inflateStream.readableLength > 0) {
      //
      // zlib still has decompressed bytes queued. Let it flow and check again
      // once they have been pushed to the message stream.
      //
      this._inflateStream.resume();
      setImmediate(() => this._finishInflateResume(cb));
      return;
    }

    this._inflateFlushDone = false;

    const error = this._inflateError;

    if (error !== null) {
      this._inflateError = null;
      this._inflateCallback = null;
      cb(error);
      return;
    }

    this._inflateCallback = null;
    this.streamMessageEnd(cb);
    this.startLoop(cb);
  }

  /**
   * Ends a binary message delivered as a stream, or moves to the next frame if
   * the message is fragmented.
   *
   * @param {Function} cb Callback
   * @private
   */
  streamMessageEnd(cb) {
    this._mask = undefined;

    if (!this._fin) {
      this._state = GET_INFO;
      return;
    }

    if (this._compressed && this._inflateStream !== null) {
      this._endInflateStream();
    }

    this._endMessageStream();
    this.resetMessageState();
    this._state = GET_INFO;
    this._loop = true;
  }

  /**
   * Releases the streaming inflater state at the end of a message. The
   * inflater itself is kept for the next message unless context takeover is
   * disabled.
   *
   * @private
   */
  _endInflateStream() {
    const perMessageDeflate = this._extensions[PerMessageDeflate.extensionName];
    const endpoint = this._isServer ? 'client' : 'server';
    const params = perMessageDeflate.params || {};

    if (params[`${endpoint}_no_context_takeover`]) {
      this._inflateStream.reset();
    } else if (this._inflatePaused) {
      //
      // The inflater may have been paused while the message stream was full.
      // Resume it so the next message can be decompressed.
      //
      this._inflateStream.resume();
    }

    this._messageLength = 0;
    this._inflatePending = [];
    this._inflatePaused = false;
    this._inflateFlushing = false;
    this._inflateFlushDone = false;
    this._inflateError = null;
  }

  /**
   * Resets the state of the message currently being received.
   *
   * @private
   */
  resetMessageState() {
    this._totalPayloadLength = 0;
    this._messageLength = 0;
    this._fragmented = 0;
    this._numFragments = 0;
    this._fragments = [];
    this._mask = undefined;
    this._maskBytes = [];
    this._maskOffset = 0;
    this._trailerWritten = false;
  }

  /**
   * Creates the stream of a binary message and emits the `'message'` event.
   *
   * @private
   */
  createMessageStream() {
    const stream = new MessageStream(this);

    this._messageStream = stream;
    this._currentStream = stream;
    this.emit('message', stream, true);
  }

  /**
   * Pushes a chunk of the binary message payload to the message stream.
   *
   * @param {Buffer} chunk A chunk of payload
   * @param {Function} cb The callback of the pending write
   * @return {Boolean} `false` if parsing must stop until the stream is read
   * @private
   */
  pushMessageStream(chunk, cb) {
    if (this._messageStream === null) return true;

    if (this._messageStream.push(chunk)) return true;

    //
    // The stream is full. Stop the parsing loop and withhold the write
    // callback until the application reads from the stream. This propagates
    // backpressure up to the socket.
    //
    this._streamBlocked = true;
    this._blockedStream = this._messageStream;
    this._messageStreamCallback = cb;
    this._loop = false;

    return false;
  }

  /**
   * Called by a message stream when it is read.
   *
   * @param {MessageStream} stream The message stream
   * @private
   */
  _readMessageStream(stream) {
    if (stream !== this._blockedStream) return;

    const cb = this._messageStreamCallback;

    if (cb === null) return;

    this._streamBlocked = false;
    this._blockedStream = null;
    this._messageStreamCallback = null;

    if (this._inflatePaused || this._inflateFlushDone) {
      this._resumeInflateStream(cb);
      return;
    }

    this.startLoop(cb);
  }

  /**
   * Ends the message stream currently being delivered.
   *
   * @private
   */
  _endMessageStream() {
    const stream = this._messageStream;

    if (stream === null) return;

    stream._finished = true;
    stream.push(null);

    //
    // The stream belongs to the message that just ended, so a subsequent
    // binary message always gets a new one. The reference used by `_abort...`
    // is `this._currentStream`, which is released when the next message
    // starts.
    //
    this._messageStream = null;
  }

  /**
   * Destroys the message stream currently being delivered because the message
   * can no longer be completed.
   *
   * @param {Error} error The reason
   * @private
   */
  _failMessageStream(error) {
    const stream = this._messageStream;

    if (stream === null) return;

    this._messageStream = null;
    this._streamBlocked = false;
    this._blockedStream = null;
    this._messageStreamCallback = null;
    stream._receiverAbort = true;
    stream.destroy(error);
  }

  /**
   * Called when the application destroys a message stream before the message
   * was completely delivered. This aborts the whole connection: the remaining
   * bytes of the message are not read and no interface to skip them is
   * provided.
   *
   * @param {MessageStream} stream The message stream
   * @param {Error} [err] The error passed to `MessageStream#destroy()`
   * @private
   */
  _abortMessageStream(stream, err) {
    if (stream !== this._currentStream) return;

    const websocket = this[kWebSocket];
    const callback = this._messageStreamCallback;

    this._messageStream = null;
    this._streamBlocked = false;
    this._blockedStream = null;
    this._messageStreamCallback = null;
    this._currentStream = null;
    this._aborted = true;
    this._loop = false;

    if (callback) callback();

    if (websocket) {
      websocket.terminate();
    } else {
      this.destroy();
    }
  }

  /**
   * Called when pushing to a message stream threw, for example because the
   * application threw from its `'_read()'` implementation.
   *
   * @param {Error} err The thrown error
   * @private
   */
  _onMessageStreamAborted(err) {
    if (this._messageStream) {
      this._messageStream._receiverAbort = true;
      this._messageStream.destroy();
    }

    this._messageStream = null;
    this._streamBlocked = false;
    this._blockedStream = null;
    this._messageStreamCallback = null;
    this.destroy(err);
  }

  /**
   * Decompresses data.
   *
   * @param {Buffer} data Compressed data
   * @param {Function} cb Callback
   * @private
   */
  decompress(data, cb) {
    const perMessageDeflate = this._extensions[PerMessageDeflate.extensionName];

    perMessageDeflate.decompress(data, this._fin, (err, buf) => {
      if (err) return cb(err);

      if (buf.length) {
        this._messageLength += buf.length;
        if (this._messageLength > this._maxPayload && this._maxPayload > 0) {
          const error = this.createError(
            RangeError,
            'Max payload size exceeded',
            false,
            1009,
            'WS_ERR_UNSUPPORTED_MESSAGE_LENGTH'
          );

          cb(error);
          return;
        }

        this._fragments.push(buf);
      }

      this.dataMessage(cb);
      if (this._state === GET_INFO) this.startLoop(cb);
    });
  }

  /**
   * Handles a data message.
   *
   * @param {Function} cb Callback
   * @private
   */
  dataMessage(cb) {
    if (!this._fin) {
      this._state = GET_INFO;
      return;
    }

    const messageLength = this._messageLength;
    const fragments = this._fragments;

    this._totalPayloadLength = 0;
    this._messageLength = 0;
    this._fragmented = 0;
    this._numFragments = 0;
    this._fragments = [];

    if (this._opcode === 2) {
      let data;

      if (this._binaryType === 'nodebuffer') {
        data = concat(fragments, messageLength);
      } else if (this._binaryType === 'arraybuffer') {
        data = toArrayBuffer(concat(fragments, messageLength));
      } else if (this._binaryType === 'blob') {
        data = new Blob(fragments);
      } else {
        data = fragments;
      }

      if (this._allowSynchronousEvents) {
        this.emit('message', data, true);
        this._state = GET_INFO;
      } else {
        this._state = DEFER_EVENT;
        setImmediate(() => {
          this.emit('message', data, true);
          this._state = GET_INFO;
          this.startLoop(cb);
        });
      }
    } else {
      const buf = concat(fragments, messageLength);

      if (!this._skipUTF8Validation && !isValidUTF8(buf)) {
        const error = this.createError(
          Error,
          'invalid UTF-8 sequence',
          true,
          1007,
          'WS_ERR_INVALID_UTF8'
        );

        cb(error);
        return;
      }

      if (this._state === INFLATING || this._allowSynchronousEvents) {
        this.emit('message', buf, false);
        this._state = GET_INFO;
      } else {
        this._state = DEFER_EVENT;
        setImmediate(() => {
          this.emit('message', buf, false);
          this._state = GET_INFO;
          this.startLoop(cb);
        });
      }
    }
  }

  /**
   * Handles a control message.
   *
   * @param {Buffer} data Data to handle
   * @return {(Error|RangeError|undefined)} A possible error
   * @private
   */
  controlMessage(data, cb) {
    if (this._opcode === 0x08) {
      if (data.length === 0) {
        this._loop = false;
        this.emit('conclude', 1005, EMPTY_BUFFER);
        this.end();
      } else {
        const code = data.readUInt16BE(0);

        if (!isValidStatusCode(code)) {
          const error = this.createError(
            RangeError,
            `invalid status code ${code}`,
            true,
            1002,
            'WS_ERR_INVALID_CLOSE_CODE'
          );

          cb(error);
          return;
        }

        const buf = new FastBuffer(
          data.buffer,
          data.byteOffset + 2,
          data.length - 2
        );

        if (!this._skipUTF8Validation && !isValidUTF8(buf)) {
          const error = this.createError(
            Error,
            'invalid UTF-8 sequence',
            true,
            1007,
            'WS_ERR_INVALID_UTF8'
          );

          cb(error);
          return;
        }

        this._loop = false;
        this.emit('conclude', code, buf);
        this.end();
      }

      this._state = GET_INFO;
      return;
    }

    if (this._allowSynchronousEvents) {
      this.emit(this._opcode === 0x09 ? 'ping' : 'pong', data);
      this._state = GET_INFO;
    } else {
      this._state = DEFER_EVENT;
      setImmediate(() => {
        this.emit(this._opcode === 0x09 ? 'ping' : 'pong', data);
        this._state = GET_INFO;
        this.startLoop(cb);
      });
    }
  }

  /**
   * Builds an error object.
   *
   * @param {function(new:Error|RangeError)} ErrorCtor The error constructor
   * @param {String} message The error message
   * @param {Boolean} prefix Specifies whether or not to add a default prefix to
   *     `message`
   * @param {Number} statusCode The status code
   * @param {String} errorCode The exposed error code
   * @return {(Error|RangeError)} The error
   * @private
   */
  createError(ErrorCtor, message, prefix, statusCode, errorCode) {
    this._loop = false;
    this._errored = true;

    const err = new ErrorCtor(
      prefix ? `Invalid WebSocket frame: ${message}` : message
    );

    Error.captureStackTrace(err, this.createError);
    err.code = errorCode;
    err[kStatusCode] = statusCode;
    return err;
  }
}

module.exports = Receiver;
