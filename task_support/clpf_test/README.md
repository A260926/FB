# Standalone CLPF test

A test that watches the Constrained Low-Pass Filter (CLPF) on its own, instead
of only comparing encoder reconstruction against decoder output (which stays
silent when both ends share the same wrong chroma enable bit or neighbour
pick).

## Run

```
bash task_support/clpf_test/run.sh
```

It rebuilds the portable production objects, compiles the test, generates small
40x40 three-plane inputs at 8 and 10 bit depth, encodes/decodes them for the
whole-frame path, and runs every subtest. On success it prints
`THOR_CLPF_TEST OK`; any mismatch is reported with the plane, coordinate and
block number of the *first* difference, e.g.

```
first mismatch plane=Y coord=(x=0,y=16) inner_block=10 filter_block=3 prod=53 oracle=52 source=52
[FAIL] luma gate
```

## Two independent implementations

* **Reference oracle** (`clpf_oracle.c/.h`) — re-derives the filter from the
  tap weights and damping constraint on plain `int` arrays. It includes no
  production CLPF code, so a shared mistake in the filter logic cannot make the
  two sides agree.
* **Production adapter** (`clpf_prod*.c`) — thin drivers over the exact
  decoder functions `clpf_frame_lbd()/clpf_frame_hbd()`,
  `create_reference_frame_*()` and the inter predictor. It is compiled twice
  (lbd/hbd) with the same SAMPLE/TEMPLATE scheme as the rest of the codebase.
  The per-block luma enable bits are fed through a real production `stream_t`
  (`initbits_dec` + `get_flc`), not a parallel bit reader.

Expected pixels always come from the pre-written source data plus the oracle;
nothing about the expected output is copied from the production code.

## Hand-checkable picture

* Luma 40x40, chroma 20x20 (4:2:0), distinct content and strides per plane.
* Luma filter-control grid is 16x16 (`fb_size_log2 = 4`): a 3x3 array of
  filter blocks with bits `1 1 1 / 0 1 0 / 1 0 1`, so adjacent enabled blocks
  sit next to disabled ones and the right/bottom blocks are partial tails.
* Inner filter blocks are the production sizes (8x8 luma, 4x4 chroma). Two
  4x4 deblock entries are forced to MODE_SKIP to exercise the skip path.
* The 8-bit and 10-bit inputs use the same spatial formula, scaled by
  `1 << (bitdepth-8)`, plus 0 and full-range spikes so the depth-scaled
  neighbourhood constraint has something to bite on.

## Subtests

1. Full-frame production CLPF vs independent oracle, all three planes, both
   depths (every visible sample compared).
2. Luma per-filter-block gating (disabled blocks stay byte-identical to the
   source) and independent U/V on/off.
3. Visible-pixel boundary clamping vs a model that keeps sampling past the
   edge; production must match the clamping oracle at the borders.
4. Bit-depth-scaled neighbourhood constraint (10-bit allowance is exactly 4x
   the 8-bit one; extreme differences are damped to zero).
5. All enables/strengths off control: the frame is untouched.
6. A successor frame reads the filtered frame through the production reference
   buffer via a zero-MV inter prediction (luma and chroma), proving the
   filtered values — not the source — are what later frames see.
7. The real `decode_frame()` whole-frame path on an encoded bitstream: frame 0
   equals the encoder reconstruction after CLPF, and the zero-MV-skip frame 1
   reproduces the published filtered reference. Run at both depths.

## Mutation coverage (verified by hand)

Each of the following was injected into the production sources and confirmed to
fail the suite, then reverted:

| injected defect | first reported failure |
| --- | --- |
| ignore luma per-block gate bits | `luma gate`, filter_block 3 |
| swap U/V chroma plane selection | plane U/V mismatch + independent U/V checks |
| sample neighbours past the right visible edge | `production does not match clamped oracle` |
| drop the `strength <<= bitdepth-8` scaling | 10-bit subtests only (8-bit stays green) |
| swap the D/E horizontal neighbours | Y, U and V plane mismatches |
