#!/usr/bin/env node
// Flexible WAV generator / CAF-PCM comparator for the ALAC parallel e2e
// checks.  Usage:
//   node make_wave.mjs write <out.wav> <channels> <bitsPerSample> <frames>
//   node make_wave.mjs compare <in.wav> <decoded.caf>
//
// The writer emits a standard 44-byte little-endian PCM header and
// deterministic per-channel waveforms (correlated L/R pairs, independent mono
// elements), mirroring tests/signal_gen.hpp at a coarse level.
import { writeFileSync, readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const mode = process.argv[2];

function writeWav(path, channels, bits, frames) {
  const bps = bits >> 3;
  const dataBytes = frames * channels * bps;
  const pcm = Buffer.alloc(44 + dataBytes);
  pcm.write('RIFF', 0);
  pcm.writeUInt32LE(pcm.length - 8, 4);
  pcm.write('WAVEfmt ', 8);
  pcm.writeUInt32LE(16, 16);
  pcm.writeUInt16LE(1, 20);            // PCM
  pcm.writeUInt16LE(channels, 22);
  pcm.writeUInt32LE(48000, 24);
  pcm.writeUInt32LE(48000 * channels * bps, 28);
  pcm.writeUInt16LE(channels * bps, 32);
  pcm.writeUInt16LE(bits, 34);
  pcm.write('data', 36);
  pcm.writeUInt32LE(dataBytes, 40);

  let seed = 123456789;
  const rnd = () => { seed = (seed * 1103515245 + 12345) & 0xffffffff; return seed >>> 0; };

  const writeSample = (off, v) => {
    if (bits === 16) pcm.writeInt16LE(v, off);
    else if (bits === 24) {
      const u = v >>> 0;
      pcm[off] = u & 0xff; pcm[off + 1] = (u >> 8) & 0xff; pcm[off + 2] = (u >> 16) & 0xff;
    } else pcm.writeInt32LE(v, off);
  };

  const full = (1 << (bits - 1)) - 1;
  for (let i = 0; i < frames; i++) {
    for (let c = 0; c < channels; c++) {
      // Pair channels (1,2),(3,4),... share a dominant tone; every channel
      // also gets its own phase/noise so elements are not identical.
      const pairBase = c % 2 === 0 ? c : c - 1;
      const tone = Math.sin(i / (23 + pairBase * 7) + pairBase) * 0.55
                 + Math.sin(i / (71 + c * 13) + c * 1.7) * 0.25;
      const noise = ((rnd() % 2001) - 1000) / 1000 * 0.08;
      let v = (tone + noise + (c === 5 ? -0.15 : 0)) * full * 0.8;
      if (v > full) v = full;
      if (v < -full) v = -full;
      writeSample(44 + (i * channels + c) * bps, Math.round(v));
    }
  }
  writeFileSync(path, pcm);
  console.log(`wrote ${path}: ${frames} frames, ${channels}ch, ${bits}-bit`);
}

function compareWavCaf(wavPath, cafPath) {
  const wave = readFileSync(wavPath).subarray(44);
  const caf = readFileSync(cafPath);
  assert.equal(caf.toString('ascii', 0, 4), 'caff');
  let at = 8;
  while (at + 12 <= caf.length) {
    const len = Number(caf.readBigUInt64BE(at + 4));
    if (caf.toString('ascii', at, at + 4) === 'data') {
      assert.equal(len, wave.length + 4, 'CAF data chunk size');
      assert.deepEqual(caf.subarray(at + 16, at + 12 + len), wave, 'PCM bytes mismatch');
      console.log(`compare OK: ${wavPath} vs ${cafPath} (${wave.length} PCM bytes)`);
      process.exit(0);
    }
    assert.ok(len <= caf.length - at - 12);
    at += 12 + len;
  }
  assert.fail('missing CAF PCM data');
}

if (mode === 'write') {
  const [, , , out, ch, bits, frames] = process.argv;
  writeWav(out, Number(ch), Number(bits), Number(frames));
} else if (mode === 'compare') {
  compareWavCaf(process.argv[3], process.argv[4]);
} else {
  console.error('unknown mode', mode);
  process.exit(2);
}
