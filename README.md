# Xvid variable framerate two-pass encoding

This tree adds real variable framerate (VFR) support to the Xvid two-pass
rate controller while keeping the fixed framerate (CFR) two-pass and single
pass interfaces, the complexity curve, zone weights and quantization
feedback unchanged.

The supported VFR scope is single threaded encoding with `max_bframes = 0`
and frame dropping disabled. CFR encoding and existing B-frame usage keep
their previous behavior exactly.

## Encoder parameters

`xvid_enc_create_t`

- `fincr = 0` selects variable framerate.
- `fbase` is then the caller supplied time base and must be in
  `1 .. 65535`. It is stored verbatim in the MPEG-4 VOL header as
  `vop_time_increment_resolution` (the historical "rewrite to 25" behavior is
  removed for this case).
- For CFR (`fincr > 0`) the fraction is simplified exactly as before.

`xvid_enc_frame_t`

- In VFR mode every input frame carries a positive `fincr` in
  `1 .. 65535`. It is the duration of that frame in `fbase` units, not a
  frame to duplicate. Frames are never expanded into fixed-rate copies.
- Frame `i` occupies the half open interval `[T_i, T_{i+1})` where
  `T_0 = 0` and `T_{i+1} = T_i + fincr_i`.

The MPEG-4 VOP timestamps (`modulo_time_base` plus `vop_time_increment`) are
written from the 64-bit cumulative duration, so they match the real
timeline even when the accumulated length exceeds 32 bits. The VOL header
signals `fixed_vop_rate = 0`.

## First pass statistics extension

Only VFR first passes write the extension; CFR passes keep the legacy file
layout and old second pass builds read them unchanged.

- A header line before the frame statistics:

  ```
  # XVID_TIMING_V1 <fbase>
  ```

- One duration line immediately before each original seven-column (or
  eight-column with `scaled_length`) statistics line:

  ```
  # XVID_DURATION <frame_num> <fincr>
  ```

  `frame_num` starts at zero and increments with no gaps. The original
  statistics columns keep their meaning.

## Second pass timing and budget

The complete timing table is read from the statistics file at encoder
creation; it is never reconstructed from the average fps of the frames fed
in afterwards.

- Positive bitrate target, computed exactly in 64-bit integer arithmetic:

  ```
  target = floor(bitrate * sum(fincr) / (8 * fbase))
  ```

  Clips shorter than one second use their real duration. The per frame
  `container_frame_overhead` is then deducted as before.
- A negative bitrate still means an explicit target size in KiB.
- Each frame presented to the second pass must carry the same `fincr` as
  the matching statistics entry; a mismatch fails the frame encode.

A timing-enabled file requires one unique, in-order, positive duration per
statistics entry and an `fbase` equal to the encoder time base. Missing,
duplicate, out-of-order, zero/negative or overflowing durations, a time base
mismatch and malformed statistics lines all make creation fail. A legacy
file without the timing header still works for a CFR second pass; a VFR
second pass refuses to guess a timing table for it, and a CFR second pass
refuses a timing-enabled file.

## VBV and curve scaling on the time model

- Before consuming frame `i`, the buffer is refilled by
  `vbv_maxrate * (fincr_i / fbase) / 8` bytes, clamped to `vbv_size`, and the
  planned frame demand is then subtracted; a negative level is an
  underflow.
- The one second peak check sums complete frames whose end time lies in
  `(T_end - 1s, T_end]`; a frame ending exactly one second ago is excluded.
  No rounded fixed-frame-count window is used.
- The minimum scene interval stays one second but is evaluated on
  accumulated time. The scaling factor `R(k,n)` is the number of bytes that
  can actually refill over the accumulated duration of frames `k..n`. The
  historical 0.9 maxrate safety factor and 10% low-water mark are retained,
  and the planned curve is rechecked against the same time model after
  scaling.

The VBV work constrains the two-pass plan only; actual encoding still uses
the existing quantization error feedback.

## Tests and example

- `sh devcheck/baseline.sh` builds the library and runs the existing
  80-frame CFR two-pass encode.
- `sh devcheck/target.sh` builds and runs `tests/vfr_2pass.c`, which runs
  four groups (`timing`, `budget`, `vbv`, `compatibility`), each ending with
  a `VFR_CASE <group> PASS` line. It independently parses the MPEG-4
  timestamps, checks the exact integer budget arithmetic, drives the VBV
  refill/peak/scaling model with different duration distributions of equal
  complexity, exercises invalid timing tables, legacy statistics files and
  two interleaved encoders, and decodes the produced streams with the
  library's own MPEG-4 decoder.
- `tests/vfr_example.c` is a command-line example that synthesizes an I420
  clip of short moving frames alternating with long held frames, runs both
  passes and saves the elementary stream and first pass statistics file.

Everything builds with just a C compiler and the system libraries via
`devcheck/build.sh`.
