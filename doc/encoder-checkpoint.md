# Encoder checkpoint format

This document describes the on-disk format produced by
`FLAC__stream_encoder_checkpoint_write()` and consumed by
`FLAC__stream_encoder_checkpoint_resume()` (declared in
`include/FLAC/stream_encoder_checkpoint.h`).

A checkpoint lets a native libFLAC stream encoder stop between frames and
continue writing the *same* FLAC file in a later process.  It is not a
finished FLAC stream: the file the encoder has written so far is left exactly
as it was (its header still has a zero MD5, an unknown total sample count and
the min/max frame sizes of whatever has been committed), and the checkpoint
carries everything needed to keep appending frames and later finish the file.

The format is deliberately plain: a version number, explicit lengths,
fixed-width little-endian integers, and a checksum.  No host byte order,
pointer, structure layout, file name, callback or other process-specific value
is stored.

## Supported configurations

Only a restricted subset can be checkpointed.  For anything else the save
functions report 0 / `false`; the normal encoder interface is unaffected.

- single-threaded (`FLAC__stream_encoder_set_num_threads(1)`, the default),
- `verify = false`,
- MD5 enabled (`do_md5 = true`, the default),
- streamable subset,
- compression level 5 defaults: mid-side stereo on (stereo only), max LPC
  order 8, min/max residual partition order 0/5, no exhaustive/escape/precision
  search, `tukey(5e-1)` apodization,
- 1 or 2 channels,
- 16 or 24 bits per sample,
- 44100 or 48000 Hz,
- explicit blocksize of 256, 1024 or 4096,
- metadata limited to the implicit STREAMINFO plus at most one SEEKTABLE with
  at most 64 points.

Saving is possible after a successful `init_stream`, `process` or
`process_interleaved` call and before `finish`, including when zero samples,
exactly one block, or a block plus the one lookahead sample are buffered.
Taking a checkpoint never advances encoding, never calls the write or seek
callbacks, never flushes a final frame, and does not modify the encoder.
Only the tell callback may be called, to learn the current byte position.

## Byte layout

All integers are unsigned little-endian.  "u8" is one byte, "u32" four,
"u64" eight.  The record is:

```
offset  size  field
0       8     magic = "FLACCPK1"
8       4     version = 1
12      8     total_size            (length of the whole record, including trailer)
20      4     flags = 0             (reserved; any other value is rejected)
24      8     position              (byte coordinate of the save point; from the tell callback)
32      8     end_offset            (byte coordinate just past the last written byte; equal to position)
40      8     streaminfo_offset     (absolute offset of the STREAMINFO block)
48      8     seektable_offset      (absolute offset of the SEEKTABLE block, 0 if none)
56      4     audio_offset          (absolute offset of the first audio frame)
--- fixed configuration (52 bytes) ---
60      4     channels
64      4     bits_per_sample
68      4     sample_rate
72      4     blocksize
76      4     max_lpc_order
80      4     qlp_coeff_precision
84      4     min_residual_partition_order
88      4     max_residual_partition_order
92      4     rice_parameter_search_dist
96      4     disable_subframe_flags (bit0 constant, bit1 fixed, bit2 verbatim; must be 0)
100     4     num_apodizations
104     8     total_samples_estimate
--- apodizations (24 bytes each) ---
112     4*6   per apodization: type, param_i0, param_i1,
               param_f[0], param_f[1], param_f[2]
--- MD5 context (88 bytes) ---
...     4*4   md5 buf[0..3]
...     4*16  md5 in[0..15]
...     8     md5 byte count
--- stream bookkeeping (44 bytes) ---
...     8     bytes_written           (bytes emitted for the current output prefix)
...     8     samples_written         (samples in fully committed frames)
...     8     total_samples           (running STREAMINFO total_samples)
...     4     current_frame_number
...     4     first_seekpoint_to_check
...     4     frames_written
...     4     min_framesize
...     4     max_framesize
--- SEEKTABLE ---
...     4     num_points            (0..64)
...     20*N  per point: sample_number (u64), stream_offset (u64), frame_samples (u32)
--- pending PCM ---
...     4     pending_samples       (0..blocksize)
...     4*C*P pending samples, sample-major, channel-minor, each a sign-extended
             two's-complement 32-bit value
--- trailer ---
...     4     crc32                 (over every preceding byte, reflected poly 0xedb88320)
```

`total_size` is exactly
`60 + 52 + 24*num_apodizations + 88 + 44 + 4 + 20*num_points + 4 +
4*channels*pending_samples + 4`, so the size depends only on the
configuration, the number of uncommitted samples and the number of seek
points — never on how long the recording is.

The pending PCM is exactly the encoder's in-memory buffer at the save point.
After `flush`, `process` and `process_interleaved` all start from the same
buffered state, so a save taken after any of them reproduces the same
continuation.

## Determinism and rejection

Saving the same live state twice produces byte-identical records: every byte
is derived from encoder state and the tell callback, with no padding,
uninitialised memory or timestamps.

A record is rejected (resume returns `NULL`, nothing is written) if:

- the magic or version is wrong,
- `total_size` disagrees with the supplied size, or the record is truncated,
- the CRC does not match,
- `flags` is nonzero, or a field holds an unsupported value,
- fields contradict each other: `position != end_offset`,
  `total_samples != samples_written`,
  `samples_written != current_frame_number * blocksize`,
  `first_seekpoint_to_check > num_points`,
  a SEEKTABLE exists but `seektable_offset` is 0 (or vice versa) or the
  metadata offsets are out of order,
  the MD5 byte count disagrees with
  `samples_written * channels * bytes_per_sample`,
  `pending_samples > blocksize`, or an apodization type is unknown.

## Resuming

The caller opens the original output file at the save point (byte
`position`).  `FLAC__stream_encoder_checkpoint_resume()` checks that
`expected_offset` and the value returned by the tell callback both equal
`position`; otherwise it fails without writing.  Restore may call the tell
callback; it never calls the write or seek callbacks.

On success a new, independent encoder is returned.  The old encoder and the
state buffer may be freed immediately; the new encoder owns its own copies of
the configuration, the SEEKTABLE, the MD5 context and the uncommitted PCM.
Feeding the remaining samples and calling `finish` then produces a file that
is byte-for-byte identical to uninterrupted encoding of the same input with
the same configuration in the same build.  `finish` patches the original
STREAMINFO and SEEKTABLE in place, in exactly the positions the original
encoder recorded.
