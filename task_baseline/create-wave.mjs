import { writeFileSync, readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const path = process.argv[3];
if (process.argv[2] === 'write') {
  const frames = 5191;
  const channels = 6;
  const pcm = Buffer.alloc(frames * channels * 2 + 44);
  pcm.write('RIFF', 0);
  pcm.writeUInt32LE(pcm.length - 8, 4);
  pcm.write('WAVEfmt ', 8);
  pcm.writeUInt32LE(16, 16);
  pcm.writeUInt16LE(1, 20);
  pcm.writeUInt16LE(channels, 22);
  pcm.writeUInt32LE(48000, 24);
  pcm.writeUInt32LE(48000 * channels * 2, 28);
  pcm.writeUInt16LE(channels * 2, 32);
  pcm.writeUInt16LE(16, 34);
  pcm.write('data', 36);
  pcm.writeUInt32LE(frames * channels * 2, 40);
  for (let i = 0; i < frames; i++) {
    for (let c = 0; c < channels; c++) {
      pcm.writeInt16LE((i % (173 - c*19) - 40) * (107 - c*11), 44 + (i*channels + c) * 2);
    }
  }
  writeFileSync(path, pcm);
} else {
  const wave = readFileSync(path).subarray(44);
  const caf = readFileSync(process.argv[4]);
  assert.equal(caf.toString('ascii', 0, 4), 'caff');
  let at = 8;
  while (at + 12 <= caf.length) {
    const len = Number(caf.readBigUInt64BE(at + 4));
    if (caf.toString('ascii', at, at + 4) === 'data') {
      assert.equal(len, wave.length + 4);
      assert.deepEqual(caf.subarray(at + 16, at + 12 + len), wave);
      process.exit(0);
    }
    assert.ok(len <= caf.length - at - 12);
    at += 12 + len;
  }
  assert.fail('missing CAF PCM data');
}
