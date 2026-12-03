minih264
==========

[![Build Status](https://travis-ci.org/lieff/minih264.svg)](https://travis-ci.org/lieff/minih264)

Small, but yet reasonably fast H264/SVC encoder single-header library with SSE/NEON optimizations.
Decoder can be popped up in future.

Disclaimer: code highly experimental.

## Comparison with [x264](https://www.videolan.org/developers/x264.html)

Rough comparison with x264 on an i7-6700K:

`x264 -I 30 --profile baseline --preset veryfast --tune zerolatency -b 0 -r 1 --qp 33 --ipratio 1.0 --qcomp 1.0 -o x264.264 --fps 30 vectors/foreman.cif --input-res 352x288 --slices 1 --threads 1`

vs

`./h264enc_x64 vectors/foreman.cif`

| x264         | minih264 |
| ------------ | -------- |
| source: ~4.6mb | 409kb |
| binary: 1.2mb | 100kb |
| time: 0,282s | 0,503s |
| out size: 320kb | 391kb  |

PSNR:
```
x264:     PSNR y:32.774824 u:38.874450 v:39.926132 average:34.084281 min:31.842667 max:36.630286
minih264: PSNR y:33.321686 u:38.858879 v:39.955914 average:34.574459 min:32.389171 max:37.174073
```

First intra frame screenshot (left-to-right: original 152064, minih264 5067, x264 5297 bytes):

![Intra screenshot](images/intra.png?raw=true)

You can compare results in motion using ffplay/mpv players on vectors/out_ref.264 and vectors/x264.264 .

## Usage

TBD

## Long-reference token API (optional)

`H264E_FRAME_TYPE_CUSTOM` addresses long-term reference pictures by their
physical slot number (`long_term_idx_use` / `long_term_idx_update`,
1..`max_long_term_reference_frames`).  A slot is mutable: once a slot is
reused, a late reference that only carries the slot number can silently
predict from the new picture.  The optional token interface gives every
successfully encoded picture that is written into a long-term slot an
immutable identity:

1. Submit a non-zero `uint64_t` label with a frame that updates a long-term
   slot: set `H264E_run_param_t::long_ref_publish_label` and pass a
   `H264E_long_ref_event_t *` in `long_ref_publish_event` (use
   `frame_type = H264E_FRAME_TYPE_CUSTOM` with `long_term_idx_update` in
   `[1..max_long_term_reference_frames]`, or an IDR with long-term frames
   enabled, which writes slot 1).
2. After `H264E_encode()` returns success, `event->published` holds the
   token `{label, generation}`; `generation` is monotonic for the encoder
   instance and `event->evicted` reports the identity displaced from the
   slot.  No token is minted unless the whole frame was encoded and its
   slot write committed.
3. Reference that exact picture on a later frame by setting
   `long_ref_use_token` to the returned token.  The encoder resolves
   `{label, generation}` to the slot currently holding that exact picture
   and drives the ordinary numeric path, so the bitstream is identical to
   the equivalent numeric-slot submission.

Tokens become invalid when their slot is replaced (by a token publish or by
the legacy numeric API), when the label is reused under a new generation
and the old generation no longer occupies a slot, or after an IDR/KEY
refresh.  Early/forged tokens, stale tokens, conflicting duplicate
reference specifications and unusable slots are rejected with
`H264E_STATUS_LONG_REF_TOKEN_INVALID` / `..._SLOT_INVALID` /
`..._DUPLICATE_TOKEN` **before** any NAL callback or reference-state
change; the next legal frame then produces the same stream as a run
without the bad call.  `H264E_long_ref_token_resolve()` is a read-only
token-to-slot query.  Leaving all `long_ref_*` fields zero/NULL preserves
the original numeric API and behaviour unchanged.

The feature is verified by a self-contained C test that generates YUV
frames (no video material), parses the real H.264 bitstream
(RefPicList long-term reordering, MMCO slot replacement, IDR refresh),
checks callback counts and encoder state around every rejection, and
compares every legal frame byte-for-byte against a numeric-only control
run:

```sh
sh task_support/token_test.sh
```

The script builds `tests/long_ref_token_test.c` into `build/`, runs it
(exit code 0 = all checks passed), dumps the valid stream to
`build/token_test_stream.h264`, and - if `ffmpeg` is available - decodes
it as an additional conformance cross-check.  `task_support/baseline.sh`
still builds and runs the original `example/encode.c` smoke test.

## SVC

Minih264 supports both spatial and temporal layers. Spatial layers are almost same as encode 2 independent AVC streams except for Intra frames prediction.
Following diagram shows minih264 SVC scheme for two spatial layers:

![SVC diargam](images/svc.png?raw=true)

That's because P frames spatial prediction are almost useless in practice. But for Intra frames there is a ~20% benefit in full resolution frame size.
Note that decoder must have both base layer I frame _and_ full resolution SVC I frame to decode whole sequence of next P frames in full resolution.

## Limitations

The following major features are not supported compared to x264 (baseline):

 * Trellis quantization.
 * Select prediction mode using Sum of Absolute Transform Differences (SATD).
 * 4x4 motion compensation.

## Interesting links

 * https://www.videolan.org/developers/x264.html
 * https://www.openh264.org/
 * https://github.com/cisco/openh264
 * http://iphome.hhi.de/suehring/tml/
 * https://github.com/oneam/h264bsd
 * https://github.com/fhunleth/hollowcore-h264
 * https://github.com/digetx/h264_decoder
 * https://github.com/lspbeyond/p264decoder
 * https://github.com/jcasal-homer/HomerHEVC
 * https://github.com/ultravideo/kvazaar
 * https://github.com/neocoretechs/h264j
 * https://github.com/jcodec/jcodec
