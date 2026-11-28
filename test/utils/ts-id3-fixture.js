/**
 * Dependency free fixtures for the inband ID3 emsg node tests.
 *
 * Builds real 188 byte MPEG-2 transport streams from scratch: PAT/PMT
 * sections, PES packets (including PTS/DTS and the data alignment
 * indicator) and complete ID3 v2.4 tags. Everything is plain JavaScript
 * so the tests run under plain `node --test` without a browser or npm
 * packages.
 */
'use strict';

var MP2T_PACKET_LENGTH = 188;

// encode a non-negative integer as four ID3 sync-safe bytes (7 bits per
// byte, high bit clear)
function syncSafe(n) {
  return [(n >>> 21) & 0x7f, (n >>> 14) & 0x7f, (n >>> 7) & 0x7f, n & 0x7f];
}

// build a complete ID3 tag. Defaults to a version 2.4.0 tag with no
// flags, so no unsynchronisation, footer or extended header is present.
function id3Tag(frames, options) {
  options = options || {};
  var body = [];
  var i;

  for (i = 0; i < frames.length; i++) {
    body = body.concat(Array.prototype.slice.call(frames[i]));
  }

  var head = [
    0x49, 0x44, 0x33, // 'ID3'
    options.version === undefined ? 0x04 : options.version,
    options.revision === undefined ? 0x00 : options.revision,
    options.flags === undefined ? 0x00 : options.flags
  ].concat(syncSafe(body.length));

  return new Uint8Array(head.concat(body));
}

// build a single ID3v2.4 frame (10 byte header + body)
function id3Frame(frameId, body) {
  var payload = Array.prototype.slice.call(body);
  var header = Array.prototype.slice.call(Buffer.from(frameId, 'ascii'))
    .concat(syncSafe(payload.length), [0x00, 0x00]);

  return new Uint8Array(header.concat(payload));
}

// a TXXX frame: UTF-8 encoding byte, description NUL, value NUL
function txxxFrame(description, value) {
  var body = [0x03]
    .concat(Array.prototype.slice.call(Buffer.from(description, 'utf8')), [0x00])
    .concat(Array.prototype.slice.call(Buffer.from(value, 'utf8')), [0x00]);

  return id3Frame('TXXX', body);
}

// encode a 33 bit PTS/DTS into the five PES timestamp bytes. `prefix`
// is the 4 bit marker field (0x2 for PTS, 0x1 for DTS).
function encodeTimestamp(prefix, timestamp) {
  var low = timestamp % 0x100000000;
  var high = Math.floor(timestamp / 0x100000000);
  var firstThree = ((high & 0x01) << 3) | ((low >>> 29) & 0x06) | 0x01;

  return [
    (prefix << 4) | firstThree,
    (low >>> 22) & 0xff,
    ((low >>> 14) | 0x01) & 0xff,
    (low >>> 7) & 0xff,
    ((low << 1) | 0x01) & 0xff
  ];
}

// assemble a PES packet (header + payload) as one byte array. When dts
// differs from pts both timestamps are written, matching H.222.0.
function pesPacket(streamId, payload, pts, dts, dataAlignmentIndicator) {
  var hasDts = typeof dts === 'number' && dts !== pts;
  var header = [
    0x00, 0x00, 0x01, streamId,
    0x00, 0x00, // PES_packet_length, patched below
    dataAlignmentIndicator ? 0x84 : 0x80,
    hasDts ? 0xc0 : 0x80,
    hasDts ? 10 : 5
  ].concat(encodeTimestamp(2, pts));

  if (hasDts) {
    header = header.concat(encodeTimestamp(1, dts));
  }

  var bytes = Array.prototype.slice.call(payload);
  var totalLength = header.length + bytes.length;

  // PES_packet_length counts everything after its own two bytes
  header[4] = ((totalLength - 6) >>> 8) & 0xff;
  header[5] = (totalLength - 6) & 0xff;

  return new Uint8Array(header.concat(bytes));
}

// maintains per-PID continuity counters while emitting 188 byte TS
// packets with payload only and stuffing
function TsPacketizer() {
  var continuityCounters = {};

  this.packet = function(pid, payloadUnitStart, payload) {
    if (payload.byteLength > 184) {
      throw new Error('test packetizer only supports payloads up to 184 bytes');
    }

    var key = pid;
    var continuity = continuityCounters[key] || 0;
    var packet = new Uint8Array(MP2T_PACKET_LENGTH);

    packet[0] = 0x47; // sync byte
    packet[1] = (payloadUnitStart ? 0x40 : 0x00) | ((pid >>> 8) & 0x1f);
    packet[2] = pid & 0xff;
    packet[3] = 0x10 | (continuity & 0x0f); // payload only
    packet.set(payload, 4);

    // remainder is transport stuffing
    for (var i = 4 + payload.byteLength; i < MP2T_PACKET_LENGTH; i++) {
      packet[i] = 0xff;
    }

    continuityCounters[key] = (continuity + 1) & 0x0f;
    return packet;
  };

  // split a PES across as many 188 byte packets as it needs, marking
  // only the first one with the payload unit start indicator
  this.packetizePes = function(pid, pes) {
    var packets = [];
    var offset = 0;
    var first = true;

    while (offset < pes.byteLength) {
      var chunk = pes.subarray(offset, offset + 184);

      packets.push(this.packet(pid, first, chunk));
      offset += chunk.byteLength;
      first = false;
    }
    return packets;
  };
}

// PAT pointing at a fixed PMT PID of 0x1000
function patPacket(packetizer) {
  var section = [
    0x00, // table_id
    0xb0, 0x11, // section syntax indicator + section length 17
    0x00, 0x01, // transport_stream_id
    0x01, // version 0, current/next indicator set
    0x00, 0x00, // section number, last section number
    0x00, 0x01, // program number 1
    0xf0, 0x00, // PMT PID 0x1000
    0x00, 0x00, 0x00, 0x00 // CRC
  ];

  return packetizer.packet(0x0000, true, new Uint8Array([0x00].concat(section)));
}

// PMT declaring the given [{type, pid}] elementary streams
function pmtPacket(packetizer, streams) {
  var entries = [];
  var i;

  for (i = 0; i < streams.length; i++) {
    entries.push(
      streams[i].type,
      0xe0 | ((streams[i].pid >>> 8) & 0x1f),
      streams[i].pid & 0xff,
      0x00, 0x00 // no ES descriptors
    );
  }

  var sectionLength = 13 + entries.length;
  var section = [
    0x02, // table_id PMT
    0xb0 | ((sectionLength >>> 8) & 0x0f),
    sectionLength & 0xff,
    0x00, 0x01, // program number
    0x01, 0x00, 0x00, // version + section numbers
    0x03, 0xff, // PCR PID
    0x00, 0x00 // no program descriptors
  ].concat(entries, [0x00, 0x00, 0x00, 0x00]); // CRC

  return packetizer.packet(0x1000, true, new Uint8Array([0x00].concat(section)));
}

// prepend an Annex B start code to a NAL unit
function annexb(nalUnit) {
  return new Uint8Array([0x00, 0x00, 0x00, 0x01].concat(Array.prototype.slice.call(nalUnit)));
}

// minimal, parser-recognised H.264 NAL units
var NAL = {
  AUD: new Uint8Array([0x09, 0x10]),
  // baseline 3.0 SPS for a small frame; the transmuxer only needs the
  // parsed config to populate the track
  SPS: new Uint8Array([
    0x67, 0x42, 0xc0, 0x1e, 0xd9, 0x00, 0xb4, 0x35,
    0xf9, 0xe1, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00,
    0x00, 0x03, 0x00, 0x3c, 0x0f, 0x16, 0x2e, 0x48
  ]),
  PPS: new Uint8Array([0x68, 0xce, 0x38, 0x80]),
  idr: function(seed) {
    return new Uint8Array([0x65, seed & 0xff, 0xaa, 0xbb]);
  },
  nonIdr: function(seed) {
    return new Uint8Array([0x41, seed & 0xff, 0xcc]);
  }
};

var ADTS_SAMPLE_RATES = [
  96000, 88200, 64000, 48000, 44100, 32000, 24000,
  22050, 16000, 12000, 11025, 8000, 7350
];

// build a single ADTS frame (AAC-LC, two channels, no CRC)
function adtsFrame(sampleRate, payload) {
  var frequencyIndex = ADTS_SAMPLE_RATES.indexOf(sampleRate);

  if (frequencyIndex < 0) {
    throw new Error('unsupported sample rate ' + sampleRate);
  }

  var frameLength = 7 + payload.byteLength;
  var frame = new Uint8Array(frameLength);

  frame[0] = 0xff;
  frame[1] = 0xf1; // MPEG-4, layer 0, no CRC
  frame[2] = (1 << 6) | ((frequencyIndex & 0x0f) << 2); // AAC-LC, stereo high bit
  frame[3] = (2 << 6) | ((frameLength >>> 11) & 0x03); // channel configuration 2
  frame[4] = (frameLength >>> 3) & 0xff;
  frame[5] = (frameLength & 0x07) << 5;
  frame.set(payload, 7);

  return frame;
}

// concatenate 188 byte packets into one transport stream byte array
function assemble(packets) {
  var stream = new Uint8Array(packets.length * MP2T_PACKET_LENGTH);

  packets.forEach(function(packet, index) {
    stream.set(packet, index * MP2T_PACKET_LENGTH);
  });
  return stream;
}

module.exports = {
  MP2T_PACKET_LENGTH: MP2T_PACKET_LENGTH,
  syncSafe: syncSafe,
  id3Tag: id3Tag,
  id3Frame: id3Frame,
  txxxFrame: txxxFrame,
  pesPacket: pesPacket,
  TsPacketizer: TsPacketizer,
  patPacket: patPacket,
  pmtPacket: pmtPacket,
  annexb: annexb,
  NAL: NAL,
  adtsFrame: adtsFrame,
  assemble: assemble
};
