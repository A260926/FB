/**
 * mux.js
 *
 * Copyright (c) Brightcove
 * Licensed Apache-2.0 https://github.com/videojs/mux.js/blob/master/LICENSE
 *
 * Generates version 1 Event Message (emsg) boxes carrying complete ID3
 * tags, as described by https://aomediacodec.github.io/id3-emsg/
 * Based on: ISO/IEC 23009-1 Section: 5.10.3.3
 */
'use strict';

var SCHEME_ID_URI = 'https://aomedia.org/emsg/ID3';
var TIMESCALE = 90000;
// an event duration of all ones means the event has no declared end
var EVENT_DURATION_UNKNOWN = 0xffffffff;

// write a non-negative integer as an unsigned 64 bit big endian value
// without relying on bitwise operations (which would truncate to 32
// bits). values up to Number.MAX_SAFE_INTEGER are supported.
var setUint64 = function(view, offset, value) {
  var high = Math.floor(value / 0x100000000);
  var low = value - (high * 0x100000000);

  view.setUint32(offset, high);
  view.setUint32(offset + 4, low);
};

// encode the emsg fields (everything except the size and type) into a
// fresh Uint8Array. messageData is copied, the caller's buffers can be
// reused afterwards without mutating the generated box.
var emsgPayload = function(presentationTime, id, messageData) {
  var schemeBytes = [];
  var i;

  for (i = 0; i < SCHEME_ID_URI.length; i++) {
    schemeBytes.push(SCHEME_ID_URI.charCodeAt(i));
  }
  // scheme_id_uri is a null terminated string; value is an empty,
  // null terminated string so it is just the terminator
  schemeBytes.push(0);

  var payload = new Uint8Array(
    4 + // version and flags
    4 + // timescale
    8 + // presentation_time
    4 + // event_duration
    4 + // id
    schemeBytes.length +
    1 + // empty value
    messageData.byteLength
  );
  var view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  var offset = 0;

  // version 1, flags 0
  payload[offset] = 0x01;
  offset += 4;

  view.setUint32(offset, TIMESCALE);
  offset += 4;

  setUint64(view, offset, presentationTime);
  offset += 8;

  view.setUint32(offset, EVENT_DURATION_UNKNOWN);
  offset += 4;

  // id is a 32 bit value maintained by the caller and allowed to wrap
  view.setUint32(offset, id >>> 0);
  offset += 4;

  payload.set(schemeBytes, offset);
  offset += schemeBytes.length;

  // empty value, null terminator only
  payload[offset] = 0;
  offset += 1;

  payload.set(messageData, offset);

  return payload;
};

/**
 * Build a version 1 emsg box wrapping an ID3 tag.
 * @param {number} presentationTime presentation time on the 90k clock
 * @param {number} id event id, consumed (and wrapped) by the caller
 * @param {Uint8Array} messageData the complete original ID3 tag bytes
 * @returns {Uint8Array} the serialized emsg box
 */
var id3EmsgBox = function(presentationTime, id, messageData) {
  var payload = emsgPayload(presentationTime, id, messageData);
  var box = new Uint8Array(payload.byteLength + 8);
  var view = new DataView(box.buffer, box.byteOffset, box.byteLength);

  view.setUint32(0, box.byteLength);
  box[4] = 'e'.charCodeAt(0);
  box[5] = 'm'.charCodeAt(0);
  box[6] = 's'.charCodeAt(0);
  box[7] = 'g'.charCodeAt(0);
  box.set(payload, 8);

  return box;
};

module.exports = {
  id3EmsgBox: id3EmsgBox,
  SCHEME_ID_URI: SCHEME_ID_URI,
  TIMESCALE: TIMESCALE
};
