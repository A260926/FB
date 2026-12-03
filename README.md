# lamejs
Fast mp3 encoder written in JavaScript.
On my machine it works 20x faster than realtime (it will encode 132 second long sample in 6.5 seconds) both on node and chrome.
lamejs is a rewrite of jump3r-code which is a rewrite of libmp3lame.

## Installation

To install via Bower or npm, simply do the following:

```bash
$ bower install lamejs --save
```

```bash
$ npm install lamejs
```

# Quick Start

```javascript
<script src='lame.all.js'></script>
<script>
var mp3Data = [];

var mp3encoder = new lamejs.Mp3Encoder(1, 44100, 128); //mono 44.1khz encode to 128kbps
var samples = new Int16Array(44100); //one second of silence replace that with your own samples
var mp3Tmp = mp3encoder.encodeBuffer(samples); //encode mp3

//Push encode buffer to mp3Data variable
mp3Data.push(mp3Tmp);

// Get end part of mp3
mp3Tmp = mp3encoder.flush();

// Write last data to the output data, too
// mp3Data contains now the complete mp3Data
mp3Data.push(mp3Tmp);

console.debug(mp3Data);
</script>
```

To use lamejs in Node.js build, you can install it from `npm`:

```
npm install lamejs
```

Then use it:

```
var lamejs = require("lamejs");
```

# Real Example

Either see [example.html](https://github.com/zhuker/lamejs/blob/master/example.html) for full example of wav file encoding in browser or use this:

```javascript
<script src='lame.all.js'></script>
<script>
channels = 1; //1 for mono or 2 for stereo
sampleRate = 44100; //44.1khz (normal mp3 samplerate)
kbps = 128; //encode 128kbps mp3
mp3encoder = new lamejs.Mp3Encoder(channels, sampleRate, kbps);
var mp3Data = [];

samples = new Int16Array(44100); //one second of silence (get your data from the source you have)
sampleBlockSize = 1152; //can be anything but make it a multiple of 576 to make encoders life easier

var mp3Data = [];
for (var i = 0; i < samples.length; i += sampleBlockSize) {
  sampleChunk = samples.subarray(i, i + sampleBlockSize);
  var mp3buf = mp3encoder.encodeBuffer(sampleChunk);
  if (mp3buf.length > 0) {
      mp3Data.push(mp3buf);
  }
}
var mp3buf = mp3encoder.flush();   //finish writing mp3

if (mp3buf.length > 0) {
    mp3Data.push(new Int8Array(mp3buf));
}

var blob = new Blob(mp3Data, {type: 'audio/mp3'});
var url = window.URL.createObjectURL(blob);
console.log('MP3 URl: ', url);
</script>
```

# Stereo

If you want to encode stereo mp3 use separate sample buffers for left and right channel

```javascript
<script src='lame.all.js'></script>
<script>
mp3encoder = new lamejs.Mp3Encoder(2, 44100, 128);
var mp3Data = [];

left = new Int16Array(44100); //one second of silence (get your data from the source you have)
right = new Int16Array(44100); //one second of silence (get your data from the source you have)
sampleBlockSize = 1152; //can be anything but make it a multiple of 576 to make encoders life easier

for (var i = 0; i < samples.length; i += sampleBlockSize) {
  leftChunk = left.subarray(i, i + sampleBlockSize);
  rightChunk = right.subarray(i, i + sampleBlockSize);
  var mp3buf = mp3encoder.encodeBuffer(leftChunk, rightChunk);
  if (mp3buf.length > 0) {
    mp3Data.push(mp3buf);
  }
}
var mp3buf = mp3encoder.flush();   //finish writing mp3

if (mp3buf.length > 0) {
    mp3Data.push(mp3buf);
}

console.log(mp3Data);
</script>
```

# Protected L/R ranges (host + interpretation exports)

For a broadcast export whose left channel is the main program and whose right
channel is a simultaneous interpretation feed, a marked segment may later be
split into two independent streams. That segment must stay plain independent
L/R coding instead of mid/side joint stereo. `Mp3Encoder` accepts an optional
protection table of **absolute input-PCM frame intervals**:

```javascript
var lamejs = require('lamejs'); // or <script src='lame.all.js'></script>

// Half-open [startFrame, endFrame) ranges on the concatenated input PCM
// timeline: frame 0 is the first sample of the first Int16Array passed to
// encodeBuffer(); the coordinate keeps advancing across every call.
var protectRanges = [
  [60000, 96000],   // host / interpretation segment
  [100000, 103000], // second marked segment
];

var mp3encoder = new lamejs.Mp3Encoder(2, 44100, 128, {
  protectRanges: protectRanges,
});
// Equivalent forms:
//   new lamejs.Mp3Encoder(2, 44100, 128, protectRanges)
//   new lamejs.Mp3Encoder(2, 44100, 128, [60000, 96000]) // single range
//   mp3encoder.setProtectRanges(protectRanges); // before first encodeBuffer

for (var i = 0; i < left.length; i += blockSize) {
  mp3Data.push(mp3encoder.encodeBuffer(
    left.subarray(i, i + blockSize),
    right.subarray(i, i + blockSize)));
}
mp3Data.push(mp3encoder.flush());

// Per-frame attribution/decision log (one record per emitted MP3 frame):
var decisions = mp3encoder.getProtectionDecisions();
```

Rules and attribution (see `src/js/ProtectRanges.js`):

- The table is frame-level: when the encoder pushes a frame and **either** of
  its two MPEG-1 granules overlaps a protected interval, the **whole frame** is
  encoded with the L/R masking thresholds (`masking_LR`) and the plain L/R
  MDCT coefficients (`mode_ext = 0`, `MPG_MD_LR_LR`), and its frame header
  advertises mode `00` (Stereo). Frame headers, side information, noise
  masking selection and bit allocation use the same code path as the ordinary
  Stereo encoder; nothing special is rewritten in the bitstream.
- All other frames keep lamejs' existing joint-stereo analysis unchanged,
  including the PE-based M/S decision and the constraint that M/S is only
  used when the L and R block types agree in both granules (the
  left/right block-type mismatch rule).
- The encoder's inherent delay is converted into the attribution rather than
  using application chunk sizes or the psychoacoustic FFT look-ahead
  window. The rolling buffer is pre-rolled with `ENCDELAY - MDCTDELAY =
  576 - 48 = 528` zero samples and each MPEG-1 frame shifts 1152 samples, so
  frame `k`'s granules cover source-timeline coordinates
  `[-528 + 1152k, -528 + 1152k + 576)` and
  `[-528 + 1152k + 576, -528 + 1152(k+1))`. Granule boundaries therefore
  sit at source frames `48 (mod 576)`. Coordinates below 0 are the encoder's
  leading zero padding (frame 0 granule 0 reaches source sample 0 only at
  its last 48 samples), so **leading silence before the first sound is
  attributed correctly** and a range starting at frame 0 still guards frame 0.
- **End padding** is handled by the existing `flush()` rounding (the
  `POSTDELAY`/`framesize` zero feed); the final one or two frames contain
  synthetic trailing zeros and their attributed coordinates run past the
  source length. A range ending at the source length guards the last frame
  that still touches real tail samples; padding-only frames do not match a
  table inside `[0, sourceLength)`.
- Chunk boundaries are irrelevant: the decision is a pure function of the
  emitted frame number and the table, and the encoder's sample accounting is
  streaming. Splitting the same input into arbitrary chunk sizes (including
  sizes that are neither 576 nor 1152, or one single `encodeBuffer` call)
  yields identical frame decisions and byte-identical MP3.
- Supported scope for the table: stereo (2 channels), MPEG-1 sample rates
  (32/44.1/48 kHz) and equal input/output sample rate (no resampling). Other
  configurations throw a descriptive error when a non-empty table is given.
- With no table (the historical `new Mp3Encoder(channels, sampleRate, kbps)`
  call), configuration and output are exactly as before — captured golden
  outputs are compared by the verification script.

Run the Node verification (real frame-header parsing, physical boundary walk,
mode coverage, ffmpeg-decoded L/R side check, and chunk-split byte/decision
equivalence):

```bash
node task_support/verify-protect.cjs
# or: bash task_support/run.sh   (runs the baseline smoke test and the verification)
```

The verification signal contains strongly correlated identical L/R material,
independent protected beds with left-only and right-only dot impulses at
known absolute frames, leading silence and a non-576/1152 tail. It asserts
that both header modes (`00` Stereo/L-R and `01` Joint Stereo with `mode_ext =
10` M/S) are actually emitted, that every marker lands in a guarded frame,
and that after decoding the stream each dot appears at the expected delay on
its own channel only.
