/**
 * mux.js
 *
 * Copyright (c) Brightcove
 * Licensed Apache-2.0 https://github.com/videojs/mux.js/blob/master/LICENSE
 *
 * Accepts program elementary stream (PES) data events and parses out
 * ID3 metadata from them, if present.
 * @see http://id3.org/id3v2.3.0
 */
'use strict';
var
  Stream = require('../utils/stream'),
  StreamTypes = require('./stream-types'),
  id3 = require('../tools/parse-id3'),
  MetadataStream;

MetadataStream = function(options) {
  var
    settings = {
      // the bytes of the program-level descriptor field in MP2T
      // see ISO/IEC 13818-1:2013 (E), section 2.6 "Program and
      // program element descriptors"
      descriptor: options && options.descriptor,
      // when true, PES payloads are delimited into whole ID3 v2.4 tags
      // (a single PES may carry several tags and a tag may span several
      // PES packets) and every emitted tag retains its complete, original
      // bytes instead of being re-assembled from its parsed frames
      inbandMetadata: options && options.inbandMetadata
    },
    // the total size in bytes of the ID3 tag currently being collected,
    // including the 10 byte ID3 header
    tagSize = 0,
    // tag data that is not complete enough to be parsed
    buffer = [],
    // the total number of bytes currently in the buffer
    bufferSize = 0,
    // inbandMetadata mode state. A single contiguous, copied byte array
    // holds the current tag while inbandTagSize stays 0 until the full
    // 10 byte header has been validated. inbandPts/inbandDts are the
    // time of the first PES fragment the tag appeared in.
    inbandBytes = null,
    inbandTagSize = 0,
    inbandPts,
    inbandDts,
    i;

  MetadataStream.prototype.init.call(this);

  // calculate the text track in-band metadata track dispatch type
  // https://html.spec.whatwg.org/multipage/embedded-content.html#steps-to-expose-a-media-resource-specific-text-track
  this.dispatchType = StreamTypes.METADATA_STREAM_TYPE.toString(16);
  if (settings.descriptor) {
    for (i = 0; i < settings.descriptor.length; i++) {
      this.dispatchType += ('00' + settings.descriptor[i].toString(16)).slice(-2);
    }
  }

  // Drop any partially collected tag. Used when a data alignment
  // indicator promises the start of a brand new tag while an earlier one
  // has not been fully received; the orphaned fragment can never be
  // completed and must not bleed into the new tag.
  var discardBuffer = function() {
    bufferSize = 0;
    buffer.length = 0;
    tagSize = 0;
    inbandBytes = null;
    inbandTagSize = 0;
    inbandPts = undefined;
    inbandDts = undefined;
  };

  // copy `length` bytes of the current PES into the contiguous inband
  // tag buffer. A fresh array is allocated for every copy so reused
  // input buffers can never mutate the collected tag.
  var appendInbandBytes = function(input, offset, length) {
    var grown = new Uint8Array(inbandBytes.byteLength + length);

    grown.set(inbandBytes);
    grown.set(input.subarray(offset, offset + length), inbandBytes.byteLength);
    inbandBytes = grown;
  };

  // In inbandMetadata mode the stream performs strict tag delimitation.
  // Only ID3v2.4 tags with no flags (so no unsynchronisation, footer or
  // extended header) and a legal sync-safe size are collected. The
  // collected bytes are always the original, complete tag bytes.
  var pushInband = function(chunk) {
    // Reassembled PES events still carry the transport stream payload
    // stuffing (0xff) that trailed the final TS packet. It is not part of
    // the tag, so trim the trailing stuffing run before delimiting. A
    // valid ID3v2.4 header and its sync-safe size never contain 0xff and
    // tag collection always stops at the declared tag length.
    var rawInput = chunk.data;
    var inputEnd = rawInput.byteLength;

    while (inputEnd > 0 && rawInput[inputEnd - 1] === 0xff) {
      inputEnd--;
    }
    var input = rawInput.subarray(0, inputEnd);
    var offset = 0;
    var take, tag;

    // if data_alignment_indicator is set in the PES header, the PES must
    // start a new ID3 tag. Anything still buffered from an unfinished tag
    // is malformed and has to be thrown away before the new collection
    // point is used. The orphaned fragment never completes the next tag.
    if (chunk.dataAlignmentIndicator && inbandBytes) {
      this.trigger('log', {
        level: 'warn',
        message: 'Discarding incomplete ID3 tag at data alignment indicator'
      });
      discardBuffer();
    }

    // a PES can carry several tags back to back, keep slicing tags out
    // of it until every byte has been consumed or held for a later PES
    while (offset < input.byteLength) {
      if (!inbandBytes) {
        // the beginning of a new tag has to start with the ID3 marker
        if (input[offset] !== 'I'.charCodeAt(0) ||
            input[offset + 1] !== 'D'.charCodeAt(0) ||
            input[offset + 2] !== '3'.charCodeAt(0)) {
          this.trigger('log', {
            level: 'warn',
            message: 'Skipping unrecognized metadata packet'
          });
          return;
        }
        // every tag inherits the time of the first PES it appears in.
        // later PES fragments, and later tags inside the same PES, never
        // overwrite it.
        inbandPts = chunk.pts;
        inbandDts = chunk.dts;
        inbandBytes = new Uint8Array(0);
      }

      // the 10 byte header may itself be split across PES packets, so
      // collect it before validating anything
      if (inbandTagSize === 0) {
        take = Math.min(10 - inbandBytes.byteLength, input.byteLength - offset);
        appendInbandBytes(input, offset, take);
        offset += take;

        if (inbandBytes.byteLength < 10) {
          // wait for the rest of the header in a following PES
          return;
        }

        // only version 2.4.0 tags with no flags are supported in this
        // mode, and the size has to be a legal sync-safe integer (high
        // bit clear on each of the four bytes)
        if (inbandBytes[3] !== 0x04 ||
            inbandBytes[4] !== 0x00 ||
            inbandBytes[5] !== 0x00 ||
            (inbandBytes[6] & 0x80) || (inbandBytes[7] & 0x80) ||
            (inbandBytes[8] & 0x80) || (inbandBytes[9] & 0x80)) {
          this.trigger('log', {
            level: 'warn',
            message: 'Skipping unrecognized metadata packet'
          });
          discardBuffer();
          return;
        }

        // ID3 reports the tag size excluding the header but it's more
        // convenient for the comparisons below to include it
        inbandTagSize = id3.parseSyncSafeInteger(inbandBytes.subarray(6, 10)) + 10;
      }

      // collect the tag body across as many PES fragments as needed
      if (inbandBytes.byteLength < inbandTagSize) {
        take = Math.min(inbandTagSize - inbandBytes.byteLength,
                        input.byteLength - offset);
        appendInbandBytes(input, offset, take);
        offset += take;

        if (inbandBytes.byteLength < inbandTagSize) {
          // the whole tag has not arrived yet, following PES packets
          // will complete it
          return;
        }
      }

      // the complete, original tag bytes are emitted as-is. They are
      // never rebuilt from the parsed frames.
      tag = {
        data: inbandBytes,
        frames: [],
        pts: inbandPts,
        dts: inbandDts
      };
      inbandBytes = null;
      inbandTagSize = 0;
      inbandPts = undefined;
      inbandDts = undefined;

      this.parseTag_(tag);
      this.trigger('data', tag);
    }
  };

  this.push = function(chunk) {
    var tag;
    if (chunk.type !== 'timed-metadata') {
      return;
    }

    if (settings.inbandMetadata) {
      pushInband.call(this, chunk);
      return;
    }

    // if data_alignment_indicator is set in the PES header,
    // we must have the start of a new ID3 tag. Assume anything
    // remaining in the buffer was malformed and throw it out
    if (chunk.dataAlignmentIndicator) {
      bufferSize = 0;
      buffer.length = 0;
    }

    // ignore events that don't look like ID3 data
    if (buffer.length === 0 &&
        (chunk.data.length < 10 ||
          chunk.data[0] !== 'I'.charCodeAt(0) ||
          chunk.data[1] !== 'D'.charCodeAt(0) ||
          chunk.data[2] !== '3'.charCodeAt(0))) {
      this.trigger('log', {
        level: 'warn',
        message: 'Skipping unrecognized metadata packet'
      });
      return;
    }

    // add this chunk to the data we've collected so far

    buffer.push(chunk);
    bufferSize += chunk.data.byteLength;

    // grab the size of the entire frame from the ID3 header
    if (buffer.length === 1) {
      // the frame size is transmitted as a 28-bit integer in the
      // last four bytes of the ID3 header.
      // The most significant bit of each byte is dropped and the
      // results concatenated to recover the actual value.
      tagSize = id3.parseSyncSafeInteger(chunk.data.subarray(6, 10));

      // ID3 reports the tag size excluding the header but it's more
      // convenient for our comparisons to include it
      tagSize += 10;
    }

    // if the entire frame has not arrived, wait for more data
    if (bufferSize < tagSize) {
      return;
    }

    // collect the entire frame so it can be parsed
    tag = {
      data: new Uint8Array(tagSize),
      frames: [],
      pts: buffer[0].pts,
      dts: buffer[0].dts
    };
    for (i = 0; i < tagSize;) {
      tag.data.set(buffer[0].data.subarray(0, tagSize - i), i);
      i += buffer[0].data.byteLength;
      bufferSize -= buffer[0].data.byteLength;
      buffer.shift();
    }

    this.parseTag_(tag);
    this.trigger('data', tag);
  };

  // parse the ID3 frames of a fully collected tag. The original tag
  // bytes are always left untouched on `tag.data`; parsing only
  // populates `tag.frames` and never rebuilds the tag from the frames.
  this.parseTag_ = function(tag) {
    var frameStart = 10, frameSize, frame, frameHeader;
    // the complete tag size, including the 10 byte header
    var tagEnd = tag.data.byteLength;

    // find the start of the first frame and the end of the tag
    if (tag.data[5] & 0x40) {
      // advance the frame start past the extended header
      frameStart += 4; // header size field
      frameStart += id3.parseSyncSafeInteger(tag.data.subarray(10, 14));

      // clip any padding off the end
      tagEnd -= id3.parseSyncSafeInteger(tag.data.subarray(16, 20));
    }

    // parse one or more ID3 frames
    // http://id3.org/id3v2.3.0#ID3v2_frame_overview
    do {
      // determine the number of bytes in this frame
      frameSize = id3.parseSyncSafeInteger(tag.data.subarray(frameStart + 4, frameStart + 8));
      if (frameSize < 1) {
        this.trigger('log', {
          level: 'warn',
          message: 'Malformed ID3 frame encountered. Skipping remaining metadata parsing.'
        });
        // If the frame is malformed, don't parse any further frames but allow previous valid parsed frames
        // to be sent along.
        break;
      }
      frameHeader = String.fromCharCode(tag.data[frameStart],
                                        tag.data[frameStart + 1],
                                        tag.data[frameStart + 2],
                                        tag.data[frameStart + 3]);


      frame = {
        id: frameHeader,
        data: tag.data.subarray(frameStart + 10, frameStart + frameSize + 10)
      };
      frame.key = frame.id;

      // parse frame values
      if (id3.frameParsers[frame.id]) {
        // use frame specific parser
        id3.frameParsers[frame.id](frame);
      } else if (frame.id[0] === 'T') {
        // use text frame generic parser
        id3.frameParsers['T*'](frame);
      } else if (frame.id[0] === 'W') {
        // use URL link frame generic parser
        id3.frameParsers['W*'](frame);
      }

      // handle the special PRIV frame used to indicate the start
      // time for raw AAC data
      if (frame.owner === 'com.apple.streaming.transportStreamTimestamp') {
        var
          d = frame.data,
          size = ((d[3] & 0x01)  << 30) |
                  (d[4]  << 22) |
                  (d[5] << 14) |
                  (d[6] << 6) |
                  (d[7] >>> 2);

        size *= 4;
        size += d[7] & 0x03;
        frame.timeStamp = size;
        // in raw AAC, all subsequent data will be timestamped based
        // on the value of this frame
        // we couldn't have known the appropriate pts and dts before
        // parsing this ID3 tag so set those values now
        if (tag.pts === undefined && tag.dts === undefined) {
          tag.pts = frame.timeStamp;
          tag.dts = frame.timeStamp;
        }
        this.trigger('timestamp', frame);
      }

      tag.frames.push(frame);

      frameStart += 10; // advance past the frame header
      frameStart += frameSize; // advance past the frame body
    } while (frameStart < tagEnd);
  };

  this.reset = function() {
    discardBuffer();
    this.trigger('reset');
  };
};
MetadataStream.prototype = new Stream();

module.exports = MetadataStream;
