/*
 * Cropping a stereo 24-bit WAV by sample frames.
 *
 * Run with:
 *   node examples/crop-stereo-24bit.mjs
 *
 * The example builds a stereo 24-bit WAV, adds cue points with non-consecutive
 * IDs, labels/regions, sample loops crossing both crop edges and a marker
 * exactly on the exclusive end frame, crops the PCM and writes the result to
 * disk. It then re-opens the written file and checks the real samples on both
 * channels, the cue/loop associations, the data chunk size and the RIFF
 * padding.
 */

import assert from 'node:assert/strict';
import { writeFileSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { registerHooks } from 'node:module';
import { existsSync } from 'node:fs';

// The library source uses extensionless relative imports. Teach Node to
// resolve them so the source tree can be imported without a bundler.
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier.startsWith('.') && !specifier.endsWith('.js') &&
        context.parentURL) {
      for (const suffix of ['.js', '/index.js']) {
        const candidate = new URL(specifier + suffix, context.parentURL);
        if (existsSync(candidate)) {
          return nextResolve(candidate.href, context);
        }
      }
    }
    return nextResolve(specifier, context);
  }
});

const { WaveFile } = await import('../index.js');

const sampleRate = 1000;

// 12 frames, stereo, 24-bit. Every frame holds a distinct value per channel so
// the crop can be checked sample by sample.
const left = [101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112];
const right = [-101, -102, -103, -104, -105, -106, -107, -108, -109, -110, -111, -112];

const wav = new WaveFile();
wav.fromScratch(2, sampleRate, '24', [left, right]);

// Cue IDs are deliberately non-consecutive and out of order in the file.
// The file below keeps cue IDs 11, 4 and 7.
//
// Note: setCuePoint() renumbers surviving points by its own rules, so the
// fixture is written by hand to keep the IDs exactly as intended.
wav.cue.chunkId = 'cue ';
wav.cue.points = [
  // A plain marker on frame 2: dropped by the crop, since the crop starts at 2
  // only if 2 is inside; here it starts at 3 so this point is dropped.
  {dwName: 11, dwPosition: 0, fccChunk: 'data',
   dwChunkStart: 0, dwBlockStart: 0, dwSampleOffset: 2},
  // A region [4, 10): crosses the crop end (end = 8), survives.
  {dwName: 4, dwPosition: 0, fccChunk: 'data',
   dwChunkStart: 0, dwBlockStart: 0, dwSampleOffset: 4},
  // A marker exactly on the exclusive end frame 8: dropped.
  {dwName: 7, dwPosition: 0, fccChunk: 'data',
   dwChunkStart: 0, dwBlockStart: 0, dwSampleOffset: 8},
];
wav.cue.dwCuePoints = wav.cue.points.length;

wav.LIST = [{
  chunkId: 'LIST',
  chunkSize: 0,
  format: 'adtl',
  subChunks: [
    {chunkId: 'labl', chunkSize: 0, dwName: 11, value: 'doomed marker'},
    {chunkId: 'labl', chunkSize: 0, dwName: 4, value: 'region that crosses the end'},
    {chunkId: 'ltxt', chunkSize: 0, dwName: 4, dwSampleLength: 6,
     dwPurposeID: 0, dwCountry: 0, dwLanguage: 0, dwDialect: 0,
     dwCodePage: 0, value: ''},
    {chunkId: 'labl', chunkSize: 0, dwName: 7, value: 'marker on the end frame'},
  ]
}, {
  chunkId: 'LIST',
  chunkSize: 0,
  format: 'INFO',
  subChunks: [
    {chunkId: 'ICMT', chunkSize: 30, value: 'not related to sample positions'},
  ]
}];

// A 'smpl' chunk with two loops. Loops are inclusive on both ends.
wav.smpl.chunkId = 'smpl';
wav.smpl.dwNumSampleLoops = 2;
wav.smpl.loops = [
  // Loop [1, 5] belongs to the surviving region (cue ID 4). It crosses the
  // crop start (3), so it is clipped to [3, 5] -> local [0, 2].
  {dwName: 4, dwType: 0, dwStart: 1, dwEnd: 5, dwFraction: 0, dwPlayCount: 0},
  // Loop [6, 11] crosses the crop end (8), clipped to [6, 7] -> local [3, 4].
  {dwName: 0, dwType: 0, dwStart: 6, dwEnd: 11, dwFraction: 0, dwPlayCount: 0},
  // Loop [0, 4] is associated to cue ID 11, which the crop removes. It must
  // not survive as a dangling reference.
  {dwName: 11, dwType: 0, dwStart: 0, dwEnd: 4, dwFraction: 0, dwPlayCount: 0},
];
wav.smpl.dwNumSampleLoops = wav.smpl.loops.length;

// Keep frames [3, 8). Two channels are cut with the same window, and the
// samples keep their 24-bit format (no resampling, no bit depth change).
const startFrame = 3;
const endFrame = 8;
wav.crop(startFrame, endFrame);

const outDir = mkdtempSync(join(tmpdir(), 'wavefile-crop-'));
const outPath = join(outDir, 'cropped.wav');
const buffer = wav.toBuffer();
writeFileSync(outPath, buffer);

// Re-open the file from disk, exactly as another tool would.
const reopened = new WaveFile(buffer);

// --- Real samples on both channels -----------------------------------------
const expectedLeft = left.slice(startFrame, endFrame);
const expectedRight = right.slice(startFrame, endFrame);
const channels = reopened.getSamples();
assert.deepEqual(channels.length, 2);
assert.deepEqual(Array.from(channels[0]), expectedLeft);
assert.deepEqual(Array.from(channels[1]), expectedRight);

// Also check the interleaved samples, so both channels of every frame match.
const interleaved = Array.from(reopened.getSamples(true, Array));
for (let i = 0; i < expectedLeft.length; i++) {
  assert.equal(interleaved[i * 2], expectedLeft[i], 'left frame ' + i);
  assert.equal(interleaved[i * 2 + 1], expectedRight[i], 'right frame ' + i);
}

// --- Format and declared sizes ---------------------------------------------
assert.equal(reopened.fmt.numChannels, 2);
assert.equal(reopened.fmt.sampleRate, sampleRate);
assert.equal(reopened.bitDepth, '24');
assert.equal(reopened.fmt.blockAlign, 6);
const expectedDataSize = (endFrame - startFrame) * 2 * 3;
assert.equal(reopened.data.chunkSize, expectedDataSize);
assert.equal(reopened.data.samples.length, expectedDataSize);

// The data chunk is 30 bytes (even), so there is no pad byte before the
// following chunk. Check the actual chunk layout on the wire as well.
assert.equal(reopened.signature.subChunks.find(
  (chunk) => chunk.chunkId === 'data').chunkSize, expectedDataSize);

// --- Cue points: original IDs kept, local positions ------------------------
const points = reopened.listCuePoints();
assert.equal(reopened.cue.points.length, 1);
assert.equal(points.length, 1);
assert.equal(points[0].dwName, 4, 'surviving cue keeps its original ID');
assert.equal(points[0].dwSampleOffset, 1, '4 - startFrame(3)');
assert.equal(points[0].label, 'region that crosses the end');
// The region is clipped to the crop window: [4, 8) -> local [1, 5).
assert.equal(points[0].dwSampleLength, 4);

// No cue point or adtl subchunk references a dropped point.
const survivingIds = new Set(points.map((point) => point.dwName));
for (const subChunk of reopened.LIST
  .filter((list) => list.format === 'adtl')
  .flatMap((list) => list.subChunks)) {
  assert.ok(survivingIds.has(subChunk.dwName),
    'adtl subchunk ' + subChunk.chunkId + ' references a missing cue: ' +
    subChunk.dwName);
}

// --- INFO tags survive untouched -------------------------------------------
assert.equal(reopened.getTag('ICMT'), 'not related to sample positions');

// --- Sample loops -----------------------------------------------------------
// Enumeration is preserved by cue ID, so the loop tied to cue 4 survives,
// the loop tied to removed cue 11 is gone, and the unassociated loop stays.
assert.equal(reopened.smpl.loops.length, 2);
const loops = reopened.smpl.loops.sort((a, b) => a.dwStart - b.dwStart);
assert.deepEqual(loops.map((loop) => [loop.dwName, loop.dwStart, loop.dwEnd]), [
  [4, 0, 2],   // [1, 5] inclusive clipped to [3, 5] -> local [0, 2]
  [0, 3, 4],   // [6, 11] inclusive clipped to [6, 7] -> local [3, 4]
]);
// No loop points to a cue point that no longer exists.
for (const loop of reopened.smpl.loops) {
  if (loop.dwName) {
    assert.ok(survivingIds.has(loop.dwName),
      'loop references a missing cue: ' + loop.dwName);
  }
}
assert.equal(reopened.smpl.dwNumSampleLoops, 2);

// --- Container and padding --------------------------------------------------
// Round-trip the reopened file again; it must be byte identical.
const again = reopened.toBuffer();
assert.deepEqual(Array.from(again), Array.from(buffer));

// The data chunk size field on the wire and the RIFF chunk size agree.
assert.equal(reopened.chunkSize, buffer.length - 8);

// --- 8-bit stereo: odd data length, pad byte --------------------------------
// A 3-frame 8-bit stereo file has 6 bytes; one frame (2 bytes) gives 2 bytes.
// Use a 1-frame mono 8-bit crop instead: odd data size, so a pad byte must
// follow the samples and the file must still re-open cleanly.
const odd = new WaveFile();
odd.fromScratch(1, sampleRate, '8', [0, 1, 2, 3, 4]);
odd.crop(0, 3); // 3 bytes, odd
const oddBuffer = odd.toBuffer();
const oddReopened = new WaveFile(oddBuffer);
assert.deepEqual(Array.from(oddReopened.getSamples()), [0, 1, 2]);
assert.equal(oddReopened.data.chunkSize, 3);
// The pad byte is not included in the declared chunk size.
assert.equal(oddBuffer.length, 12 + 8 + 16 + 8 + 3 + 1);

// --- Transactional failure --------------------------------------------------
const before = new WaveFile(buffer);
const snapshot = before.toBuffer();
for (const badCall of [
  () => before.crop(1.5, 3),
  () => before.crop(-1, 2),
  () => before.crop(4, 2),
  () => before.crop(0, 99),
]) {
  assert.throws(badCall);
  // Nothing changed after each rejected call.
  assert.deepEqual(Array.from(before.toBuffer()), Array.from(snapshot));
}

// --- The regular open/save path is unchanged --------------------------------
const plain = new WaveFile(buffer);
const plainBuffer = plain.toBuffer();
assert.deepEqual(Array.from(plainBuffer), Array.from(buffer));
assert.equal(plain.listCuePoints().length, 1);

console.log('cropped stereo file:', outPath);
console.log('frames kept:', expectedLeft.length,
  '| data bytes:', expectedDataSize,
  '| cue IDs:', points.map((point) => point.dwName).join(','),
  '| loops:', loops.length,
  '| padding: none');
console.log('all checks passed');
