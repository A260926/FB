'use strict';

const { Readable } = require('stream');

/**
 * A readable stream for a binary message.
 *
 * The stream is pushed by the `Receiver` as payload bytes arrive. Backpressure
 * is propagated all the way to the underlying socket: when `push()` returns
 * false the receiver stops parsing and withholds the callback of the pending
 * socket chunk until the stream is read again.
 *
 * @extends Readable
 */
class MessageStream extends Readable {
  /**
   * Creates a MessageStream instance.
   *
   * @param {Receiver} receiver The receiver that feeds this stream
   * @private
   */
  constructor(receiver) {
    super();

    this._receiver = receiver;

    //
    // Set to `true` once the end of the message is reached. It is used to tell
    // a normal automatic destruction (which happens after `'end'`) apart from
    // the application destroying the stream before the message is complete.
    //
    this._finished = false;

    //
    // Set to `true` when the receiver destroys the stream itself, for example
    // because the connection was closed. In that case the destruction must
    // not abort the connection again.
    //
    this._receiverAbort = false;
  }

  /**
   * Implements `Readable.prototype._read()`.
   *
   * @private
   */
  _read() {
    this._receiver._readMessageStream(this);
  }

  /**
   * Implements `Readable.prototype._destroy()`.
   *
   * @param {Error} err The error
   * @param {Function} callback Callback
   * @private
   */
  _destroy(err, callback) {
    //
    // Destroying the stream before the application has read it to the end
    // discards the message, so the whole connection is aborted. `'end'` is
    // emitted only after every chunk of the message has been consumed.
    //
    if (!this._readableState.endEmitted && !this._receiverAbort) {
      this._receiver._abortMessageStream(this, err);
    }

    callback(err);
  }
}

module.exports = MessageStream;
