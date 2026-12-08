/**
 * @file m3u8/line-stream.js
 */
import Stream from '@videojs/vhs-utils/es/stream.js';
import { isCompleteLine } from './parse-stream';

/**
 * A stream that buffers string input and generates a `data` event for each
 * line.
 *
 * @class LineStream
 * @extends Stream
 */
export default class LineStream extends Stream {
  constructor() {
    super();
    this.buffer = '';
    this.skipNewline = false;
  }

  /**
   * Add new data to be parsed.
   *
   * @param {string} data the text to process
   */
  push(data) {
    let nextNewline;

    if (this.skipNewline) {
      // the line before this chunk was already handed over early
      this.skipNewline = false;
      if (data[0] === '\n') {
        data = data.substring(1);
      } else if (data[0] === '\r' && data[1] === '\n') {
        data = data.substring(2);
      }
    }

    this.buffer += data;
    nextNewline = this.buffer.indexOf('\n');

    for (; nextNewline > -1; nextNewline = this.buffer.indexOf('\n')) {
      this.trigger('data', this.buffer.substring(0, nextNewline));
      this.buffer = this.buffer.substring(nextNewline + 1);
    }

    // Live origins push each playlist update as it is written and usually
    // leave the newline of the last line for the next update, which can be a
    // whole target duration away. Hand over a trailing line that is already
    // complete instead of sitting on the newest segment until then.
    if (this.buffer && isCompleteLine(this.buffer)) {
      this.trigger('data', this.buffer);
      this.buffer = '';
      this.skipNewline = true;
    }
  }
}
