/**
 * @file m3u8/line-stream.js
 */
import Stream from '@videojs/vhs-utils/es/stream.js';

/**
 * A stream that buffers string input and generates a `data` event for each
 * line.
 *
 * A line is handed over only when its line feed (`\n`) has been received.
 * This keeps a line that is split across arbitrarily fragmented `push` calls
 * (single bytes, chunks cut inside quoted attributes or around `,`, or even
 * between `\r` and `\n`) identical to the line produced by a single write.
 * The carriage return of a CRLF ending stays on the line and is trimmed by
 * `ParseStream`. A final line without a trailing newline is delivered when
 * the caller pushes the terminating newline or calls `end()` on the parser.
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
    let nextNewline;

    this.buffer += data;
    nextNewline = this.buffer.indexOf('\n');

    for (; nextNewline > -1; nextNewline = this.buffer.indexOf('\n')) {
      this.trigger('data', this.buffer.substring(0, nextNewline));
      this.buffer = this.buffer.substring(nextNewline + 1);
    }
  }
}
