# Deinterlacing regression support

The clips are small MPEG-2 elementary streams, 64x48 YUV420, eight pictures
with I/P/B reordering (two of the eight pictures are delivered through the
drain/flush calls). No external decoder or media download is used.

## Clips

- `progressive.m2v` - progressive synthetic colour test pattern.
- `bff.m2v` - interlaced, **bottom field first**: the two fields have visibly
  distinct patterns on alternating physical rows (even rows are the dark
  field, odd rows the bright field).
- `tff.m2v` - the same interlaced content as `bff.m2v` but **top field
  first**, so the even (dark) rows become the first display field. Generated
  by flipping only the `top_field_first` bit.
- `mixed.m2v` - per-picture flags in display order alternate between
  progressive (pass through untouched) and bottom-field-first interlaced.
  Progressive pictures deliberately break the interlaced run, and the last
  progressive and interlaced pictures arrive while draining. Generated from
  `bff.m2v` by flipping picture coding extension flag bits only; no
  reconstruction syntax changes.

`tff.m2v` and `mixed.m2v` are regenerated deterministically by
`gen_fixtures.py` (invoked from `run.sh`). The generator only rewrites the
`top_field_first` and `progressive_frame` bits inside picture coding
extension start codes, so decoding with deinterlacing disabled yields the
same pixels as the source clip.

## Tests

`run.sh` builds the decoder in a temporary directory and runs:

1. `observe.c` - prints how many complete rows match between deinterlace off
   and on, split by row parity, for every clip and plane.
2. `deint_unit` - direct unit checks of the display deinterlacer with
   hand-built picture buffers: a stationary block is woven (its other field
   is kept) for both field orders, a block without history is spatially
   rebuilt, the top/bottom image edges use the single available neighbour,
   and a progressive picture clears the weave history.
3. `deint_regress` - drives the real decoder API (create, header, frame
   decode, flush) on every clip. For each displayed picture it verifies that:
   - a progressive picture is byte identical to the deinterlace-off output;
   - an interlaced picture keeps its first display field's physical rows
     byte for byte on Y, Cb and Cr (even rows for TFF, odd rows for BFF);
   - every rebuilt other-field pixel is an interpolation of first-field rows
     only, including edge rows, with a minimum number of changed pixels so a
     whole-frame passthrough cannot pass;
   - single-core and multi-core slice outputs are identical;
   - the same rules hold for frames delivered by normal reads and by the
     drain/flush calls.

Run it from the repository root:

```
sh task_support/run.sh
```
