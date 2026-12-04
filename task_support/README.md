Run `sh task_support/run.sh` from the source root. The clips are small MPEG-2
elementary streams, 64x48 YUV420, eight pictures with I/P/B reordering.
`progressive.m2v` uses a progressive synthetic color test pattern.
`bff.m2v` uses two visibly distinct patterns on alternating rows of
each component and was encoded bottom-field-first.

The script builds the upstream `mpeg2dec` example and compares its
ordinary decode and built-in deinterlacing output. The progressive
clip must be identical with either setting. For the interlaced clip
the script reports how many complete rows match in each parity.

Deinterlacer regression
-----------------------

`sh task_support/run_regression.sh` builds the library and runs the
reproducible C regression (`deinterlace_regression.c`) through the public
decoder API, covering both the single-core and multi-core strip paths and the
flush/drain that delivers the B-reorder tail.

`gen_fixtures.c` derives two extra clips from `bff.m2v` by editing
picture-coding-extension header bits only, so their ordinary decode is
byte-for-byte identical to `bff.m2v`:

  * `tff.m2v`   - same pixels, every picture top-field-first.
  * `mixed.m2v` - interlaced clip with progressive pictures at display
                  order 3, 5 and 6 (picture-coding-extension pictures 1, 4, 6
                  in coding order).

The clips distinguish the cases by construction:

  * `progressive.m2v` has `progressive_frame=1` on every picture.
  * `bff.m2v` has `top_field_first=0`, so the first displayed field is the
    bottom field (odd physical rows, the bright row pattern).
  * `tff.m2v` has `top_field_first=1`, so the first displayed field is the
    top field (even physical rows, the dark row pattern).
  * `mixed.m2v` interleaves the two picture kinds in one B-reordered stream.

The regression verifies, against the same input decoded with deinterlacing
off, that:

  * progressive pictures and every ordinary (deinterlace-off) decode are
    unchanged;
  * the first displayed field of every interlaced picture is byte-exact on
    Y, Cb and Cr at its physical row parity, for both field orders;
  * every other second-field pixel is reconstructed from the first field
    with the edge-adaptive spatial rule (picture edges reuse the single real
    row, columns are clamped to real image pixels);
  * the weave history follows display order and is dropped at stream start,
    after a reset, and after a progressive picture;
  * single-core and multi-core outputs match and the drain frames obey the
    same rules.

Shared display buffer mode keeps forcing deinterlacing off, as before.
