# Thor Video Codec 
Implementation of [https://tools.ietf.org/html/draft-fuldseth-netvc-thor](https://tools.ietf.org/html/draft-fuldseth-netvc-thor)

## Build

Windows: Use Visual Studio with build/Thor.sln.

Mac/Linux:

    make -j8

Binaries will appear in the build/ directory.

## Usage

encoder:        Thorenc -cf config.txt -if in.yuv -of str.bit -rf out.yuv -qp N -width [width] -height [height] -f [framerate] -stat out.stat -qp [quant] -n [num frames]

A y4m file can be provided for input, and it will override width, height and framerate values given on the command-line.

decoder:        Thordec str.bit out.dec.yuv

## Intra block copy (-ibc)

`-ibc 1` enables a real block-copy mode that competes with intra, inter,
skip, merge and bi-prediction inside the normal RDO superblock search.  Copy
blocks take their prediction from already reconstructed samples of the same
picture, then carry ordinary transform-coded residual (which may be zero).

Supported configuration (anything else is rejected before output is opened):

* 8-bit I420 (`subsample 420`, `bitdepth 8`, `input_bitdepth 8`)
* I and P pictures
* `num_reorder_pics 0`
* `interp_ref 0`
* deblocking and CLPF remain enabled and run as usual

Default is `-ibc 0`, which keeps the original bitstream bytes and behaviour
byte-for-byte.

### Bitstream identity

`-ibc 1` writes the eight literal ASCII bytes `THORIBC1` at the very start of
the file, followed by the normal sequence/frame framing.  The decoder sniffs
that prefix; streams without it are decoded exactly as before.  Copy blocks
are signalled in the new syntax by a block mode plus a signed copy vector
(absolute value as a universal VLC with an explicit sign bit per component);
the vector components are even full-resolution luma displacements, and the
residual uses the existing block coefficient coding.

### Statistics

    Thorenc ... -ibc 1 -ibc_stats encoder.stats
    Thordec stream.bit out.yuv -ibc_stats decoder.stats

After a successful complete file, each writes one line:

    THOR_IBC_STATS_V1 width height frames copy_blocks nonzero_residual_blocks zero_residual_blocks max_abs_dx max_abs_dy

The counts are the final selected (encoder) or decoded (decoder) copy blocks,
never RDO candidates.  Encoder and decoder reports must match.

### Shared prediction entry point

`common/ibc.h` declares `thor_ibc_predict8`, the shared I420 copy predictor
used by the real encoder and decoder copy blocks:

    int thor_ibc_predict8(const thor_ibc_plane planes[3],
        int x, int y, int width, int height, int dx, int dy,
        uint8_t *dst[3], const ptrdiff_t dst_stride[3]);

It validates the complete source rectangle in all three planes (range,
even alignment, disjointness from the destination and per-sample committed
state) and returns non-zero without touching any destination byte when the
copy is illegal.  `examples/ibc_demo.c` exports `thor_ibc_example()` and is
linked and invoked by the fixed test consumer.

The copy source is always the current picture's pre-loop-filter
reconstruction.  Deblocking, CLPF and the reference update still run after
the picture is reconstructed, and copy blocks are treated as intra blocks by
deblocking.  Per-picture copy availability is reset at the start of every
picture, so a following P picture references the filtered whole-picture
reconstruction only.

### Tests and sample artifacts

    bash task_support/run.sh target

rebuilds the production binaries from the current sources, links the shared
API and the example, runs the fixed legal/invalid API samples, generates a
five-frame 256x128 repeated-pane clip in C, encodes and decodes it with real
Thorenc/Thordec (`-ibc 1`, deblocking and CLPF on), checks exact-size
identical reconstruction, the new-format prefix, matching positive copy /
non-zero residual / zero residual counts with displacement reaching 64, saves
`.task-build/enabled.bit`, `.task-build/enabled.recon.yuv`,
`.task-build/enabled.decoded.yuv` and the two stats files, verifies the frozen
`task_support/legacy.bit`/`legacy.yuv` and the `-ibc 0` byte-exact stream,
checks unsupported configurations fail before opening output, rejects a
truncated new stream, and runs the registered `task_support/ibc_cases.c`
groups (availability, residual, search_commit, stream).

`bash task_support/run.sh baseline` runs only the original five-frame
encode/decode baseline.

Note: the harness helper `run.sh` uses `mktemp`; if the environment's default
temporary directory is not writable, set `TMPDIR` to a writable directory or
place a `mktemp` wrapper earlier in `PATH`.
