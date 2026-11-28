/**
 * Node-only tests for the `inbandMetadata` Transmuxer option.
 *
 * The option carries complete ID3 v2.4 tags inside version 1 emsg boxes
 * prepended to remuxed MP4 segments. These tests build real 188 byte
 * transport streams, drive the public Transmuxer, and parse every box
 * with independent, local parsers (the library's own emsg parser is
 * deliberately not used to prove the output).
 */
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const {Transmuxer} = require('../lib/mp4/transmuxer');
const MetadataStream = require('../lib/m2ts/metadata-stream');
const fixture = require('./utils/ts-id3-fixture');

const VIDEO_PID = 0x0100;
const AUDIO_PID = 0x0101;
const META_PID = 0x0102;

// ---------------------------------------------------------------------------
// independent, local box parsers (do not use the library emsg parser here)
// ---------------------------------------------------------------------------

function walkBoxes(bytes) {
  const buffer = Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const boxes = [];
  let offset = 0;

  while (offset + 8 <= buffer.length) {
    const size = buffer.readUInt32BE(offset);

    assert.ok(size >= 8 && offset + size <= buffer.length, 'valid top level box');
    boxes.push({
      type: buffer.toString('ascii', offset + 4, offset + 8),
      start: offset,
      size: size
    });
    offset += size;
  }
  assert.equal(offset, buffer.length, 'boxes cover the whole buffer');
  return boxes;
}

function findChildBoxes(buffer, type) {
  const found = [];
  let offset = 8;

  while (offset + 8 <= buffer.length) {
    const size = buffer.readUInt32BE(offset);
    const childType = buffer.toString('ascii', offset + 4, offset + 8);

    if (childType === type) {
      found.push({start: offset, size: size});
    }
    offset += size;
  }
  return found;
}

// parse a version 1 emsg box straight from the serialized bytes
function parseEmsgV1(bytes, box) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const payload = box.start + 8;

  assert.equal(bytes[box.start + 8], 0x01, 'emsg version 1');
  assert.deepEqual([bytes[box.start + 9], bytes[box.start + 10], bytes[box.start + 11]],
    [0, 0, 0], 'emsg flags zero');

  const timescale = view.getUint32(payload + 4);
  const presentationTime =
    view.getUint32(payload + 8) * 0x100000000 + view.getUint32(payload + 12);
  const eventDuration = view.getUint32(payload + 16);
  const id = view.getUint32(payload + 20);

  let cursor = payload + 24;
  const schemeStart = cursor;

  while (bytes[cursor] !== 0) {
    cursor++;
  }
  const schemeIdUri = Buffer.from(bytes.subarray(schemeStart, cursor)).toString('ascii');
  cursor++; // scheme terminator

  const valueStart = cursor;
  while (bytes[cursor] !== 0) {
    cursor++;
  }
  const value = Buffer.from(bytes.subarray(valueStart, cursor)).toString('ascii');
  cursor++; // value terminator

  const messageData = bytes.subarray(cursor, box.start + box.size);

  return {
    version: 1,
    timescale: timescale,
    presentationTime: presentationTime,
    eventDuration: eventDuration,
    id: id,
    schemeIdUri: schemeIdUri,
    value: value,
    messageData: messageData
  };
}

// resolve every trun data_offset inside a moof and the absolute byte the
// first sample of each trun points at
function parseMoof(bytes, moofBox) {
  const buffer = Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const moofBuffer = buffer.subarray(moofBox.start, moofBox.start + moofBox.size);
  const trafs = findChildBoxes(moofBuffer, 'traf');
  const truns = [];

  trafs.forEach(function(traf) {
    const trafBuffer = moofBuffer.subarray(traf.start, traf.start + traf.size);

    findChildBoxes(trafBuffer, 'trun').forEach(function(trun) {
      // trun full box: header 8, version/flags 4, sample_count 4, data_offset 4
      const sampleCount = trafBuffer.readUInt32BE(trun.start + 12);
      const dataOffset = trafBuffer.readUInt32BE(trun.start + 16);

      truns.push({
        sampleCount: sampleCount,
        dataOffset: dataOffset,
        absoluteSampleOffset: moofBox.start + dataOffset
      });
    });
  });

  return truns;
}

function readFtypBrands(initSegment) {
  const buffer = Buffer.from(initSegment.buffer, initSegment.byteOffset, initSegment.byteLength);
  const size = buffer.readUInt32BE(0);

  assert.equal(buffer.toString('ascii', 4, 8), 'ftyp', 'first init box is ftyp');
  return buffer.toString('ascii', 8, size);
}

// ---------------------------------------------------------------------------
// transport stream builders
// ---------------------------------------------------------------------------

function psi(packetizer, streams) {
  return [
    fixture.patPacket(packetizer),
    fixture.pmtPacket(packetizer, streams)
  ];
}

function defaultStreams() {
  return [
    {type: 0x1b, pid: VIDEO_PID},
    {type: 0x0f, pid: AUDIO_PID},
    {type: 0x15, pid: META_PID}
  ];
}

// two video access units so the written presentation range has duration
function videoPackets(packetizer, firstPts, firstDts) {
  var first = fixture.pesPacket(0xe0, new Uint8Array([
    ...fixture.annexb(fixture.NAL.AUD),
    ...fixture.annexb(fixture.NAL.SPS),
    ...fixture.annexb(fixture.NAL.PPS),
    ...fixture.annexb(fixture.NAL.idr(1))
  ]), firstPts, firstDts, true);

  var second = fixture.pesPacket(0xe0, new Uint8Array([
    ...fixture.annexb(fixture.NAL.AUD),
    ...fixture.annexb(fixture.NAL.nonIdr(2))
  ]), firstPts + 3000, firstDts + 3000, true);

  return []
    .concat(packetizer.packetizePes(VIDEO_PID, first))
    .concat(packetizer.packetizePes(VIDEO_PID, second));
}

function audioPackets(packetizer, pts, sampleRate, payloadBytes) {
  var adts = fixture.adtsFrame(sampleRate, new Uint8Array(payloadBytes));
  var pes = fixture.pesPacket(0xc0, adts, pts, pts, true);

  return packetizer.packetizePes(AUDIO_PID, pes);
}

function metadataPackets(packetizer, tag, pts, dts, dataAlignmentIndicator) {
  var pes = fixture.pesPacket(0xfc, tag, pts, dts === undefined ? pts : dts,
    dataAlignmentIndicator === undefined ? true : dataAlignmentIndicator);

  return packetizer.packetizePes(META_PID, pes);
}

function buildStream(packets) {
  return fixture.assemble(packets);
}

function makeTransmuxer(options) {
  var tx = new Transmuxer(options);
  var collected = {data: [], errors: [], id3Frames: [], logs: []};

  tx.on('data', function(event) {
    collected.data.push(event);
  });
  tx.on('error', function(error) {
    collected.errors.push(error);
  });
  tx.on('id3Frame', function(frame) {
    collected.id3Frames.push(frame);
  });
  tx.on('log', function(log) {
    collected.logs.push(log);
  });

  return {tx: tx, collected: collected};
}

function emsgBoxes(event) {
  return walkBoxes(event.data).filter(function(box) {
    return box.type === 'emsg';
  });
}

// ===========================================================================
// framing
// ===========================================================================

test('framing: two tags in one PES are both emitted, in order, on one PTS', function() {
  var packetizer = new fixture.TsPacketizer();
  var tagA = fixture.id3Tag([fixture.txxxFrame('a', '1')]);
  var tagB = fixture.id3Tag([fixture.txxxFrame('b', '2'), fixture.id3Frame('XYZX', [1, 2, 3])]);
  var combined = new Uint8Array(tagA.length + tagB.length);

  combined.set(tagA);
  combined.set(tagB, tagA.length);

  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, combined, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [0xde, 0xad]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  assert.equal(harness.collected.data.length, 1);
  var boxes = emsgBoxes(harness.collected.data[0]);
  assert.equal(boxes.length, 2, 'two emsg boxes');

  var first = parseEmsgV1(harness.collected.data[0].data, boxes[0]);
  var second = parseEmsgV1(harness.collected.data[0].data, boxes[1]);

  assert.equal(first.id, 0);
  assert.equal(second.id, 1, 'ids follow emission order');
  assert.deepEqual(Array.from(first.messageData), Array.from(tagA), 'complete first tag bytes');
  assert.deepEqual(Array.from(second.messageData), Array.from(tagB),
    'complete second tag bytes, unknown frame retained');
  assert.equal(first.presentationTime, second.presentationTime, 'same PES PTS reused');
});

test('framing: a tag spanning PES packets keeps the first PES PTS', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('span', 'tag')]);

  // two PES packets: the first only carries the opening bytes, the
  // second carries the rest and uses a different PTS
  var firstPes = fixture.pesPacket(0xfc, tag.subarray(0, 7), 90000, 90000, true);
  var restPes = fixture.pesPacket(0xfc, tag.subarray(7), 123456, 123456, false);

  var packets = psi(packetizer, defaultStreams())
    .concat(packetizer.packetizePes(META_PID, firstPes))
    .concat(packetizer.packetizePes(META_PID, restPes))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [1, 2]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var boxes = emsgBoxes(harness.collected.data[0]);
  assert.equal(boxes.length, 1);
  var emsg = parseEmsgV1(harness.collected.data[0].data, boxes[0]);

  assert.deepEqual(Array.from(emsg.messageData), Array.from(tag), 'tag reassembled whole');
  // base 90000 + first PES pts 90000 - origin dts 90000
  assert.equal(emsg.presentationTime, 90000, 'anchored to the first PES PTS');
});

test('framing: even the split 10 byte header is reassembled across PES packets', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('header', 'split')]);

  var headPes = fixture.pesPacket(0xfc, tag.subarray(0, 4), 90000, 90000, true);
  var bodyPes = fixture.pesPacket(0xfc, tag.subarray(4), 90000, 90000, false);

  var packets = psi(packetizer, defaultStreams())
    .concat(packetizer.packetizePes(META_PID, headPes))
    .concat(packetizer.packetizePes(META_PID, bodyPes))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [3, 4]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var emsg = parseEmsgV1(harness.collected.data[0].data, emsgBoxes(harness.collected.data[0])[0]);

  assert.deepEqual(Array.from(emsg.messageData), Array.from(tag));
});

test('framing: data alignment indicator discards the unfinished fragment and logs', function() {
  var packetizer = new fixture.TsPacketizer();
  var orphan = fixture.id3Tag([fixture.txxxFrame('old', 'incomplete')]);
  var fresh = fixture.id3Tag([fixture.txxxFrame('new', 'complete')]);

  var partialPes = fixture.pesPacket(0xfc, orphan.subarray(0, 8), 90000, 90000, true);
  var alignedPes = fixture.pesPacket(0xfc, fresh, 90000, 90000, true);

  var packets = psi(packetizer, defaultStreams())
    .concat(packetizer.packetizePes(META_PID, partialPes))
    .concat(packetizer.packetizePes(META_PID, alignedPes))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [5, 6]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  assert.ok(harness.collected.logs.some(function(log) {
    return /Discarding incomplete ID3 tag/.test(log.message);
  }), 'discard was logged');

  var boxes = emsgBoxes(harness.collected.data[0]);
  assert.equal(boxes.length, 1, 'the orphan never produces an emsg');
  var emsg = parseEmsgV1(harness.collected.data[0].data, boxes[0]);

  assert.deepEqual(Array.from(emsg.messageData), Array.from(fresh),
    'orphan bytes were not merged into the new tag');
});

test('framing: strict MetadataStream rejects v2.3, flags and illegal sync-safe sizes', function() {
  var ms = new MetadataStream({inbandMetadata: true});
  var tags = [];
  var logs = [];

  ms.on('data', function(tag) {
    tags.push(tag);
  });
  ms.on('log', function(log) {
    logs.push(log);
  });

  var v23 = fixture.id3Tag([fixture.id3Frame('PRIV', [1])], {version: 3});
  var flagged = fixture.id3Tag([fixture.id3Frame('PRIV', [1])], {flags: 0x40});
  var badSyncSafe = fixture.id3Tag([fixture.id3Frame('PRIV', [1])]);
  badSyncSafe[9] = 0x80; // illegal high bit in a sync-safe size byte

  ms.push({type: 'timed-metadata', pts: 1, dts: 1, dataAlignmentIndicator: true, data: v23});
  ms.push({type: 'timed-metadata', pts: 1, dts: 1, dataAlignmentIndicator: true, data: flagged});
  ms.push({type: 'timed-metadata', pts: 1, dts: 1, dataAlignmentIndicator: true, data: badSyncSafe});

  assert.equal(tags.length, 0);
  assert.equal(logs.length, 3);
});

test('framing: reusing an input buffer after flush cannot mutate emitted bytes', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('stable', 'bytes')]);
  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [7, 8]));
  var stream = buildStream(packets);
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(stream);
  harness.tx.flush();

  var emsg = parseEmsgV1(harness.collected.data[0].data,
    emsgBoxes(harness.collected.data[0])[0]);
  var emittedCopy = Array.from(emsg.messageData);

  // the segment has been emitted; reuse and overwrite the input buffer
  // the way a caller recycling transport buffers would
  stream.fill(0x00);

  assert.deepEqual(Array.from(emsg.messageData), emittedCopy, 'emitted tag is stable');
  assert.deepEqual(Array.from(emsg.messageData), Array.from(tag), 'matches the original tag');
});

// ===========================================================================
// timeline
// ===========================================================================

test('timeline: B frame offset, non-zero base and 44.1kHz audio map onto the media axis', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('time', 'bframe')]);
  var base = 90000;
  var tagPts = 90000;
  var firstDts = 89999; // first frame presentation leads decode by one tick

  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, tagPts, tagPts))
    .concat(videoPackets(packetizer, 90000, firstDts))
    .concat(audioPackets(packetizer, 90000, 44100, [9, 10]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: base});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var event = harness.collected.data[0];
  var emsg = parseEmsgV1(event.data, emsgBoxes(event)[0]);

  assert.equal(emsg.version, 1);
  assert.equal(emsg.timescale, 90000);
  assert.equal(emsg.schemeIdUri, 'https://aomedia.org/emsg/ID3');
  assert.equal(emsg.value, '', 'value is empty');
  assert.equal(emsg.eventDuration, 0xffffffff);
  // base + expanded tag PTS - video origin DTS
  assert.equal(emsg.presentationTime, base + tagPts - firstDts);
});

test('timeline: keepOriginalTimestamps uses base + expanded PTS with no origin shift', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('keep', 'original')]);
  var base = 90000;

  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(videoPackets(packetizer, 90000, 89999))
    .concat(audioPackets(packetizer, 90000, 44100, [11]));
  var harness = makeTransmuxer({
    inbandMetadata: true,
    keepOriginalTimestamps: true,
    baseMediaDecodeTime: base
  });

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var emsg = parseEmsgV1(harness.collected.data[0].data,
    emsgBoxes(harness.collected.data[0])[0]);

  assert.equal(emsg.presentationTime, base + 90000);
});

test('timeline: a 33 bit rollover yields an emsg time above 32 bits', function() {
  var rollover = Math.pow(2, 33);
  var packetizer = new fixture.TsPacketizer();
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: rollover});

  // first flush establishes the timeline just below the wrap point
  var first = psi(packetizer, defaultStreams())
    .concat(videoPackets(packetizer, rollover - 90000, rollover - 90000))
    .concat(audioPackets(packetizer, rollover - 90000, 44100, [12]));

  harness.tx.push(buildStream(first));
  harness.tx.flush();

  // second flush: raw PTS wraps to a small value, rollover expands it
  var packetizer2 = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('roll', 'over')]);
  var second = psi(packetizer2, defaultStreams())
    .concat(metadataPackets(packetizer2, tag, 45000))
    .concat(videoPackets(packetizer2, 45000, 45000))
    .concat(audioPackets(packetizer2, 45000, 44100, [13]));

  harness.tx.push(buildStream(second));
  harness.tx.flush();

  assert.equal(harness.collected.data.length, 2);
  var event = harness.collected.data[1];
  var emsg = parseEmsgV1(event.data, emsgBoxes(event)[0]);
  var expected = rollover + (rollover + 45000) - (rollover - 90000);

  assert.ok(emsg.presentationTime > 0xffffffff, 'above the 32 bit boundary');
  assert.equal(emsg.presentationTime, expected);
  assert.ok(emsg.presentationTime <= Number.MAX_SAFE_INTEGER);
});

test('timeline: audio-only 44.1kHz output compares on the audio sample clock', function() {
  var packetizer = new fixture.TsPacketizer();
  var base = 90000;
  var tag = fixture.id3Tag([fixture.txxxFrame('audio', 'only')]);
  var streams = [
    {type: 0x0f, pid: AUDIO_PID},
    {type: 0x15, pid: META_PID}
  ];

  var packets = [fixture.patPacket(packetizer), fixture.pmtPacket(packetizer, streams)]
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [14, 15]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: base});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var event = harness.collected.data[0];
  assert.equal(event.type, 'audio');
  var emsg = parseEmsgV1(event.data, emsgBoxes(event)[0]);

  // audio origin dts 90000, so the media time is exactly the base
  assert.equal(emsg.presentationTime, base);

  // a tag whose 90k time falls well after the next audio sample is
  // held. The comparison stays exact on the 44.1kHz sample clock.
  var packetizer2 = new fixture.TsPacketizer();
  var futureTag = fixture.id3Tag([fixture.txxxFrame('audio', 'future')]);

  var packets2 = [fixture.patPacket(packetizer2), fixture.pmtPacket(packetizer2, streams)]
    .concat(metadataPackets(packetizer2, futureTag, 900000))
    .concat(audioPackets(packetizer2, 180000, 44100, [16, 17]));

  harness.tx.push(buildStream(packets2));
  harness.tx.flush();

  assert.equal(emsgBoxes(harness.collected.data[1]).length, 0, 'future tag held back');
  var coalesce = harness.tx.transmuxPipeline_.coalesceStream;
  assert.equal(coalesce.pendingEmsgTags.length, 1, 'tag waits for a later segment');

  // lenient default reading still accepts a v2.3 tag that inband mode
  // rejects, without changing the default event behavior
  var lenientHarness = makeTransmuxer({});
  var v23Tag = fixture.id3Tag([fixture.id3Frame('PRIV', [1])], {version: 3, flags: 0x40});
  var packetizer3 = new fixture.TsPacketizer();
  var packets3 = psi(packetizer3, defaultStreams())
    .concat(metadataPackets(packetizer3, v23Tag, 180000))
    .concat(videoPackets(packetizer3, 180000, 180000))
    .concat(audioPackets(packetizer3, 180000, 44100, [18]));

  lenientHarness.tx.push(buildStream(packets3));
  lenientHarness.tx.flush();
  assert.equal(lenientHarness.collected.data[0].metadata.length, 1, 'default still reads v2.3 tags');
  assert.equal(emsgBoxes(lenientHarness.collected.data[0]).length, 0);
});

// ===========================================================================
// placement
// ===========================================================================

test('placement: emsg boxes precede the first moof and trun offsets still resolve media', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('place', 'ment')]);
  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [0xde, 0xad, 0xbe, 0xef]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var event = harness.collected.data[0];
  var boxes = walkBoxes(event.data);
  var firstMoofIndex = boxes.findIndex(function(box) {
    return box.type === 'moof';
  });

  assert.ok(firstMoofIndex > 0, 'a box precedes the first moof');
  boxes.slice(0, firstMoofIndex).forEach(function(box) {
    assert.equal(box.type, 'emsg', 'everything before the first moof is an emsg');
  });

  // every trun data_offset must resolve to the payload of the mdat that
  // immediately follows its moof. The leading emsg bytes must not be
  // added to those offsets.
  boxes.forEach(function(box, index) {
    if (box.type !== 'moof') {
      return;
    }

    var nextBox = boxes[index + 1];
    assert.equal(nextBox.type, 'mdat', 'moof is immediately followed by its mdat');

    parseMoof(event.data, box).forEach(function(trun) {
      assert.equal(trun.absoluteSampleOffset, nextBox.start + 8,
        'trun data_offset resolves to the mdat payload, emsg bytes excluded');
    });
  });

  // the first written video sample is still the AUD NAL (09 10) prefixed
  // by its four byte length. Audio moof is unshifted ahead of the video
  // moof, so the second moof carries the video track.
  var videoMoof = boxes.filter(function(box) {
    return box.type === 'moof';
  })[1];
  var videoTrun = parseMoof(event.data, videoMoof)[0];
  var sampleStart = videoTrun.absoluteSampleOffset;

  assert.deepEqual(Array.from(event.data.subarray(sampleStart, sampleStart + 6)),
    [0x00, 0x00, 0x00, 0x02, 0x09, 0x10], 'AUD sample bytes are unchanged');

  // the audio mdat payload is the raw ADTS frame content, unchanged
  var audioMoof = boxes.filter(function(box) {
    return box.type === 'moof';
  })[0];
  var audioTrun = parseMoof(event.data, audioMoof)[0];
  assert.equal(event.data[audioTrun.absoluteSampleOffset], 0xde, 'audio sample bytes unchanged');

  // the init segment gains the aid3 compatible brand and nothing else
  var brands = readFtypBrands(event.initSegment);
  assert.ok(brands.includes('aid3'), 'aid3 compatible brand present');
  assert.ok(brands.includes('isom') && brands.includes('avc1'));
});

test('placement: future tags wait for a later flush and the right endpoint is open', function() {
  var packetizer = new fixture.TsPacketizer();
  var inRangeTag = fixture.id3Tag([fixture.txxxFrame('in', 'range')]);
  var endTag = fixture.id3Tag([fixture.txxxFrame('end', 'point')]); // lands on the open end
  var lateTag = fixture.id3Tag([fixture.txxxFrame('late', 'drop')]);

  // video media axis range: [90000, 96000)
  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, inRangeTag, 90000))
    .concat(metadataPackets(packetizer, endTag, 96000))
    .concat(metadataPackets(packetizer, lateTag, 89999))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [20]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var first = harness.collected.data[0];
  var firstEmsg = parseEmsgV1(first.data, emsgBoxes(first)[0]);
  assert.equal(emsgBoxes(first).length, 1, 'only the in-range tag is emitted');
  assert.deepEqual(Array.from(firstEmsg.messageData), Array.from(inRangeTag));
  assert.ok(harness.collected.logs.some(function(log) {
    return /older than the segment presentation range/.test(log.message);
  }), 'the late tag is dropped with a log');

  var coalesce = harness.tx.transmuxPipeline_.coalesceStream;
  assert.equal(coalesce.pendingEmsgTags.length, 1, 'end tag retained for later');

  // second flush covers a later range, the waiting tag is emitted next
  var packetizer2 = new fixture.TsPacketizer();
  var packets2 = psi(packetizer2, defaultStreams())
    .concat(videoPackets(packetizer2, 96000, 96000))
    .concat(audioPackets(packetizer2, 96000, 44100, [21]));

  harness.tx.push(buildStream(packets2));
  harness.tx.flush();

  var second = harness.collected.data[1];
  var boxes = emsgBoxes(second);
  assert.equal(boxes.length, 1);
  var secondEmsg = parseEmsgV1(second.data, boxes[0]);
  assert.equal(secondEmsg.id, 1, 'id consumed in emission order');
  assert.deepEqual(Array.from(secondEmsg.messageData), Array.from(endTag));
  assert.equal(coalesce.pendingEmsgTags.length, 0);
});

test('placement: duplicate tags with the same PTS are both kept with distinct ids', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('same', 'content')]);
  var duplicated = new Uint8Array(tag.length * 2);

  duplicated.set(tag);
  duplicated.set(tag, tag.length);

  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, duplicated, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [22]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var boxes = emsgBoxes(harness.collected.data[0]);
  assert.equal(boxes.length, 2);
  var first = parseEmsgV1(harness.collected.data[0].data, boxes[0]);
  var second = parseEmsgV1(harness.collected.data[0].data, boxes[1]);

  assert.deepEqual(Array.from(first.messageData), Array.from(second.messageData));
  assert.equal(first.id, 0);
  assert.equal(second.id, 1);
});

test('placement: emsg ids wrap at 32 bits without rewinding the counter', function() {
  var packetizer = new fixture.TsPacketizer();
  var tags = [
    fixture.id3Tag([fixture.txxxFrame('wrap', 'one')]),
    fixture.id3Tag([fixture.txxxFrame('wrap', 'two')]),
    fixture.id3Tag([fixture.txxxFrame('wrap', 'three')])
  ];
  var packets = psi(packetizer, defaultStreams());

  tags.forEach(function(tag) {
    packets = packets.concat(metadataPackets(packetizer, tag, 90000));
  });
  packets = packets
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [29]));

  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});
  // arm the counter two emissions below the 32 bit boundary
  harness.tx.push(buildStream([fixture.patPacket(packetizer)])); // create the pipeline
  harness.tx.transmuxPipeline_.coalesceStream.nextEmsgId = 0xfffffffe;

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  var ids = emsgBoxes(harness.collected.data[0]).map(function(box) {
    return parseEmsgV1(harness.collected.data[0].data, box).id;
  });

  assert.deepEqual(ids, [0xfffffffe, 0xffffffff, 0x00000000], 'ids wrap at 32 bits');
  assert.equal(harness.tx.transmuxPipeline_.coalesceStream.nextEmsgId, 0x100000001,
    'the monotonic counter itself keeps advancing past the wrap');
});

test('placement: a metadata-only flush emits no media and keeps the tag', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('meta', 'only')]);
  var metaOnlyStreams = [{type: 0x15, pid: META_PID}];
  var packets = [fixture.patPacket(packetizer), fixture.pmtPacket(packetizer, metaOnlyStreams)]
    .concat(metadataPackets(packetizer, tag, 90000));
  var harness = makeTransmuxer({inbandMetadata: true});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  assert.equal(harness.collected.data.length, 0, 'no empty media segment');
  var coalesce = harness.tx.transmuxPipeline_.coalesceStream;
  assert.equal(coalesce.pendingEmsgTags.length, 1, 'tag is not consumed');

  // media arriving later consumes the waiting tag
  var packetizer2 = new fixture.TsPacketizer();
  var mediaPackets = psi(packetizer2, defaultStreams())
    .concat(videoPackets(packetizer2, 90000, 90000))
    .concat(audioPackets(packetizer2, 90000, 44100, [23]));

  harness.tx.push(buildStream(mediaPackets));
  harness.tx.flush();

  assert.equal(emsgBoxes(harness.collected.data[0]).length, 1);
  assert.equal(coalesce.pendingEmsgTags.length, 0);
});

test('placement: reset and setBaseMediaDecodeTime clear fragments and queued tags', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('cleared', 'state')]);
  var packets = psi(packetizer, [{type: 0x15, pid: META_PID}])
    .concat(metadataPackets(packetizer, tag, 90000));
  var harness = makeTransmuxer({inbandMetadata: true});

  harness.tx.push(buildStream(packets));
  harness.tx.flush();

  // the pipeline is created on the first push, grab its streams now
  var coalesce = harness.tx.transmuxPipeline_.coalesceStream;

  assert.equal(coalesce.pendingEmsgTags.length, 1);

  harness.tx.reset();
  assert.equal(coalesce.pendingEmsgTags.length, 0, 'queued tags cleared');
  assert.equal(coalesce.nextEmsgId, 0, 'id counter untouched while nothing was emitted');

  // an unfinished fragment in a metadata stream is cleared by reset, so
  // a fresh tag afterwards parses on its own (checked on a standalone
  // stream so the live transmuxer pipeline is not fed extra tags)
  var standalone = new MetadataStream({inbandMetadata: true});
  var reparsed = [];

  standalone.on('data', function(t) {
    reparsed.push(t);
  });
  standalone.push({
    type: 'timed-metadata',
    pts: 1,
    dts: 1,
    dataAlignmentIndicator: true,
    data: tag.subarray(0, 6)
  });
  standalone.reset();
  standalone.push({
    type: 'timed-metadata',
    pts: 2,
    dts: 2,
    dataAlignmentIndicator: true,
    data: tag
  });
  assert.equal(reparsed.length, 1);
  assert.equal(reparsed[0].pts, 2);

  // setBaseMediaDecodeTime also drops queued tags
  var packetizer2 = new fixture.TsPacketizer();
  var packets2 = psi(packetizer2, [{type: 0x15, pid: META_PID}])
    .concat(metadataPackets(packetizer2, tag, 90000));

  harness.tx.push(buildStream(packets2));
  harness.tx.flush();
  assert.equal(coalesce.pendingEmsgTags.length, 1);
  harness.tx.setBaseMediaDecodeTime(54321);
  assert.equal(coalesce.pendingEmsgTags.length, 0);
});

test('placement: an invalid timestamp mapping errors the flush and reset recovers', function() {
  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('bad', 'time')]);
  var packets = psi(packetizer, defaultStreams())
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [24]));
  var harness = makeTransmuxer({inbandMetadata: true, baseMediaDecodeTime: 90000});

  harness.tx.push(buildStream(packets));
  // inject a tag with no PTS directly at the metadata boundary
  harness.tx.transmuxPipeline_.metadataStream.push({
    type: 'timed-metadata',
    dataAlignmentIndicator: true,
    data: tag
  });
  harness.tx.flush();

  assert.equal(harness.collected.errors.length, 1, 'a single error for the flush');
  assert.equal(harness.collected.data.length, 0, 'no partial media is emitted');

  harness.tx.reset();

  var packetizer2 = new fixture.TsPacketizer();
  var recovered = psi(packetizer2, defaultStreams())
    .concat(metadataPackets(packetizer2, tag, 90000))
    .concat(videoPackets(packetizer2, 90000, 90000))
    .concat(audioPackets(packetizer2, 90000, 44100, [25]));

  harness.tx.push(buildStream(recovered));
  harness.tx.flush();

  assert.equal(harness.collected.data.length, 1, 'valid input works after reset');
  assert.equal(emsgBoxes(harness.collected.data[0]).length, 1);
});

test('placement: raw AAC input and remux:false are rejected without media', function() {
  var aac = new Uint8Array(fs.readFileSync(
    path.join(__dirname, 'segments', 'test-aac-segment.aac')));

  var aacHarness = makeTransmuxer({inbandMetadata: true});
  aacHarness.tx.push(aac);
  aacHarness.tx.flush();

  assert.equal(aacHarness.collected.errors.length, 1);
  assert.match(aacHarness.collected.errors[0].message, /raw AAC/);
  assert.equal(aacHarness.collected.data.length, 0);

  var packetizer = new fixture.TsPacketizer();
  var tag = fixture.id3Tag([fixture.txxxFrame('no', 'remux')]);
  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [26]));
  var remuxHarness = makeTransmuxer({inbandMetadata: true, remux: false});

  remuxHarness.tx.push(buildStream(packets));
  remuxHarness.tx.flush();

  assert.equal(remuxHarness.collected.errors.length, 1);
  assert.match(remuxHarness.collected.errors[0].message, /remux/);
  assert.equal(remuxHarness.collected.data.length, 0);
});

test('placement: default mode is unchanged - no emsg, identical media, events preserved', function() {
  var packetizer = new fixture.TsPacketizer();
  // a strict v2.4 tag both modes can read
  var tag = fixture.id3Tag([fixture.txxxFrame('default', 'mode')]);
  var packets = psi(packetizer, defaultStreams())
    .concat(metadataPackets(packetizer, tag, 90000))
    .concat(videoPackets(packetizer, 90000, 90000))
    .concat(audioPackets(packetizer, 90000, 44100, [27, 28]));
  var input = buildStream(packets);

  var inband = makeTransmuxer({baseMediaDecodeTime: 90000, inbandMetadata: true});
  var plain = makeTransmuxer({baseMediaDecodeTime: 90000});

  inband.tx.push(input);
  inband.tx.flush();
  plain.tx.push(input);
  plain.tx.flush();

  // default output contains no emsg boxes and keeps its original bytes
  assert.equal(emsgBoxes(plain.collected.data[0]).length, 0);
  var plainBoxes = walkBoxes(plain.collected.data[0].data);
  assert.ok(plainBoxes.every(function(box) {
    return box.type === 'moof' || box.type === 'mdat';
  }));

  // the inband media suffix (everything after its emsg boxes) is byte for
  // byte identical to the default moof/mdat output
  var inbandEvent = inband.collected.data[0];
  var inbandBoxes = walkBoxes(inbandEvent.data);
  var leadingEmsgBytes = inbandBoxes.filter(function(box) {
    return box.type === 'emsg';
  }).reduce(function(total, box) {
    return total + box.size;
  }, 0);
  var mediaSuffix = inbandEvent.data.subarray(leadingEmsgBytes);

  assert.equal(mediaSuffix.length, plain.collected.data[0].data.length);
  assert.deepEqual(Array.from(mediaSuffix), Array.from(plain.collected.data[0].data));

  // the default ftyp has no aid3 brand, the inband one does
  assert.ok(!readFtypBrands(plain.collected.data[0].initSegment).includes('aid3'));
  assert.ok(readFtypBrands(inbandEvent.initSegment).includes('aid3'));

  // metadata and id3Frame events still fire in both modes, and the
  // lenient v2.3/extended-header tag is read in the default mode
  assert.equal(plain.collected.data[0].metadata.length, 1);
  assert.equal(plain.collected.id3Frames.length, 1);
  assert.equal(inband.collected.data[0].metadata.length, 1);
  assert.equal(inband.collected.id3Frames.length, 1);
});
