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

## Long-term reference tokens

`H264E_FRAME_TYPE_CUSTOM` can name persistent references by physical long-term
slot (`long_term_idx_use` / `long_term_idx_update`). For incremental screen
recording the application usually knows which complete picture will be
referenced again, but a slot number alone is unsafe: once the slot is
rewritten a late reference silently points at the new picture.

Set `H264E_run_param_t::long_term_info` (with `frame_type ==
H264E_FRAME_TYPE_CUSTOM`) to use the optional token interface instead:

```c
H264E_long_term_info_t info = {0};
info.label = 0x0123456789ABCDEFull;  // non-zero application label
info.update_slot = 1;                // publish this frame into slot 1
info.ref_valid = 0;                  // or: reference a previously published token

H264E_run_param_t run = {0};
run.frame_type = H264E_FRAME_TYPE_CUSTOM;
run.long_term_info = &info;
H264E_encode(enc, scratch, &run, &frame, &coded, &size);

// on success only:
// info.new_token    - token of this frame (label, instance-wide generation, slot)
// info.evicted_token - token previously in update_slot, now invalid
```

A submission may:
 * not update a long-term slot (`update_slot == 0`, frame becomes the
   short-term reference) or drop the frame (`update_slot == -1`),
 * publish the frame into `update_slot` (a token is issued only if the whole
   frame encoded successfully and `label != 0`), or
 * reference an existing token and publish the frame into another slot.

Tokens carry the label plus a monotonically increasing generation counter, so
re-using a label can't revive an old token, and replacing a slot invalidates
the token previously stored there (returned as `evicted_token`). An IDR refresh
invalidates all tokens. A numeric `long_term_idx_update` also invalidates the
token of the slot it overwrites.

Early/stale tokens, duplicate active labels and unusable slots are rejected
with `H264E_STATUS_BAD_LONG_TERM_TOKEN` / `H264E_STATUS_BAD_LONG_TERM_SLOT`
before any NALU callback runs and before reference state changes, so the next
valid frame produces exactly the same bitstream as if the bad call never
happened. The numeric `long_term_idx_use` / `long_term_idx_update` interface
keeps working unchanged.

`example/long_term_token_test.c` exercises this against the real bitstream;
run it with `sh task_support/long_term_token_test.sh`.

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
