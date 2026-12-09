/**
 * @file m3u8/line-stream.js
 */
import Stream from '@videojs/vhs-utils/es/stream.js';

/**
 * A stream that buffers string input and generates a `data` event for each
 * line. A line is only delivered once its terminating newline has been seen,
 * so input may be split into arbitrary chunks (even single bytes) without
 * changing the emitted lines. A trailing line without a newline is held back
 * until `end()` is called.
 *
 * @class LineStream
 * @extends Stream
 */
export default class LineStream extends Stream {
  constructor() {
    super();
    this.buffer = '';
  }

  /**
   * Add new data to be parsed.
   *
   * @param {string} data the text to process
   */
  push(data) {
    if (typeof data !== 'string' || data.length === 0) {
      return;
    }

    this.buffer = this.buffer.length ? this.buffer + data : data;

    let start = 0;
    let nextNewline = this.buffer.indexOf('\n');

    for (; nextNewline > -1; nextNewline = this.buffer.indexOf('\n', start)) {
      this.trigger('data', this.buffer.slice(start, nextNewline));
      start = nextNewline + 1;
    }

    // keep only the unfinished tail instead of re-copying the whole buffer
    // on every newline
    if (start) {
      this.buffer = this.buffer.slice(start);
    }
  }

  /**
   * Deliver any buffered text that did not end with a newline.
   */
  end() {
    if (this.buffer.length) {
      const line = this.buffer;

      this.buffer = '';
      this.trigger('data', line);
    }
  }
}
