# Granule pull API

`granule.h` / `granule.c` add a bounded, single-threaded push-input /
pull-output Layer III session to libmad. The decoder object
(`struct mad_granule_decoder`, opaque) owns every input byte and all codec
state; the caller never lends a buffer that must stay valid after the call
returns.

## State lifetime

A session moves through the following states, all held inside one
fixed-size object:

1. **Empty / feeding.** `mad_granule_feed()` copies compressed bytes into
   an internal ring buffer and does no spectral or synthesis work. Feeding,
   querying (`mad_granule_progress`) and zero-length feeds never advance
   the decoder and never run a scalefactor/Huffman or synthesis pass.
2. **Frame prepared.** The first `mad_granule_next()` that can make
   progress linearizes one physical frame (plus a bounded 8-byte
   post-frame-header lookahead and the 8-byte bit-reader guard), decodes
   the header, CRC word and the **whole** side information, and assembles
   the reservoir main_data. Header, CRC and side-information failures are
   therefore reported before any granule of that frame is synthesized.
3. **Granule in flight.** Each successful `mad_granule_next()` runs exactly
   one granule through the shared `mad_layer3_granule()` primitive
   (scalefactors, Huffman, joint stereo, IMDCT, overlap-add) and exactly one
   18-subband-step range through the shared `mad_synth_range()` primitive,
   then delivers 576 native fixed-point samples per channel (288 with
   `MAD_OPTION_HALFSAMPLERATE`, at half the sample rate). The second
   granule of an MPEG-1 frame is never computed before the first is pulled.
4. **Frame finalized.** After the last granule of a physical frame (two for
   MPEG-1, one for MPEG-2 LSF) the reservoir preload runs once, the frame
   bytes are released and `physical_frames` advances. The reservoir bytes
   the next frame will back-reference are retained in the owned buffer;
   the next frame's slots cannot overwrite data that is still being read.
5. **Finished.** `mad_granule_finish()` (idempotent) marks the input
   complete. `next()` drains the remaining real frames and then returns
   `MAD_GRANULE_END` repeatedly without further work. No feed is accepted
   after finish until a reset. A partial physical frame at finish fails with
   `MAD_ERROR_BUFLEN`; guard bytes are never treated as a new frame.
6. **Latched error.** A bitstream error latches the session: further
   `next()` calls return `MAD_GRANULE_ERROR`, the `mad_error` code is
   available through `mad_granule_progress()`, and the already delivered
   PCM prefix and counters are preserved unchanged.

### What survives suspension between granules

After the first granule of an MPEG-1 frame is delivered, the caller may
move or overwrite its own input buffers, feed more bytes, query progress,
or drive other decoder instances before pulling again. The decoder retains
inside the object:

- the full frame side information, including the **SCFSI** bands that let
  the second granule reuse the first granule's scalefactors;
- the exact main_data bit pointer and the remaining bit count
  (`mad_layer3_context.ptr` / `.bits_left`);
- the Layer III overlap-add history (`frame.overlap`, embedded storage);
- the polyphase filterbank history and its 16-entry phase
  (`mad_synth.filter` / `.phase`), so each 18-step range continues the
  filterbank exactly where the previous one stopped;
- the reservoir bytes carried from earlier physical frames.

No full-history snapshots, background threads, whole-stream audio storage
or replay from the start are involved.

## Backpressure and bounded memory

- The compressed ring holds `16384 - 1449` bytes and the linearized region
  (largest ordinary Layer III frame, 1441 bytes, plus 8 bytes of lookahead)
  is at most 1449 bytes, so owned compressed data plus a pending frame never
  exceeds 16384 bytes regardless of stream length. An empty instance accepts
  at least 8192 bytes in one feed.
- `feed()` copies only what currently fits and reports the copied count in
  `*accepted` (which can be 0 under backpressure). All other workspace —
  reservoir, frame, side-information context, overlap, filterbank and PCM —
  has constant size. A `NULL` data pointer is valid only with length 0.
- A frame whose next-frame lookahead is not yet buffered stays queued and
  `next()` returns `MAD_GRANULE_NEED_INPUT`; no partial decode is attempted.
  After `finish()` the last frame is allowed to end without a successor.

## Errors and recovery

- Invalid API arguments (`NULL` decoder/accepted/progress/pcm, `NULL` data
  with nonzero length, unsupported option bits in `mad_granule_new`) return
  `-1` / `NULL` without latching a stream error or changing codec state.
- Main-data errors (for example `MAD_ERROR_BADHUFFDATA`) are encountered
  only when the granule that owns them is reached. If the first granule is
  valid and the error is in the second granule's Huffman data, the first
  `next()` still delivers its correct 576 samples; the second `next()`
  reports the error and locks the session. A completed granule is
  irrevocable and is never concealed or re-synthesized.
- `mad_granule_reset()` (a no-op on `NULL`) discards all compressed data,
  reservoir, overlap, filterbank phase, EOF and error state while keeping
  the construction options; the instance then behaves exactly like a newly
  constructed one, including accepting feeds again.

## Progress semantics

`mad_granule_progress()` has no side effects. `granules` counts successful
granule syntheses, `sample_frames` counts delivered samples per channel,
and `physical_frames` increases only after the last granule of a physical
frame and its reservoir finalization. The counters reflect completed work,
not API call counts, and stay at the successful prefix after an error.

## Format scope and relationship to the existing API

Supported inputs are unlabelled, fixed-version / fixed-sample-rate /
fixed-channel-count MPEG-1 and MPEG-2 (LSF) Layer III streams at ordinary
bit rates: mono and stereo, variable bit rate and padding, CRC-protected
frames, long/start/short/stop and mixed blocks, and joint (MS/intensity)
stereo. Free-format bit rates, MPEG-2.5 and Layers I/II are rejected. A
header that changes version, sample rate or channel count mid-stream is
rejected before its PCM is delivered.

The new entry does not call `mad_frame_decode()` and never decodes a frame
speculatively. Instead:

- `mad_frame_decode()`/`mad_layer_III()` and the granule session call the
  same per-granule core, `mad_layer3_granule()` (the full-frame entry loops
  it over both granules), preserving the full-frame error and PCM behavior;
- `mad_synth_frame()` and the granule session call the same range synthesis
  core, `mad_synth_range()`; a full frame is simply one range covering all
  subband steps, so per-granule PCM is bit-identical to the full-frame
  output concatenated granule by granule;
- the existing synchronous APIs keep their whole-frame failure conventions.

When the build force-includes `task_support/work.h`,
`MAD_GRANULE_SPECTRAL_BEGIN()` and `MAD_GRANULE_SYNTH_BEGIN()` count
granule-core and synthesis attempts (including a failing granule). Without
that header the macros are no-ops, so the library builds unchanged on its
own.
