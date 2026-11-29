const assert = require('node:assert/strict');
const {Mp3Encoder} = require('../src/js/index.js');
const encoder = new Mp3Encoder(1, 44100, 128);
const samples = new Int16Array(2304);
for (let i = 0; i < samples.length; ++i) samples[i] = Math.round(10000 * Math.sin(i / 14));
const stream = Buffer.concat([encoder.encodeBuffer(samples.subarray(0, 987)),
    encoder.encodeBuffer(samples.subarray(987)), encoder.flush()].map(chunk => Buffer.from(chunk)));
let frames = 0;
for (let offset = 0; offset < stream.length; ++frames) {
    assert.equal(stream[offset], 0xff);
    assert.equal(stream[offset + 1] & 0xfe, 0xfa);
    assert.equal((stream[offset + 2] >> 4), 9);
    assert.equal((stream[offset + 2] >> 2) & 3, 0);
    offset += Math.floor(144 * 128000 / 44100) + ((stream[offset + 2] >> 1) & 1);
    assert.ok(offset <= stream.length);
}
assert.equal(frames, 3);
console.log('lamejs baseline encoded=2304 mp3-frames=3');
