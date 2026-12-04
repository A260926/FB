Examples
========
Examples of external files for use with Kvazaar.

## Region of interest (roi) files
A simple text file can be used with the `--roi` switch to setup regions of interest for encoding.
Header row of the file will tell how many regions the encoded frames are divided (columns, rows).
The header must be followed by a data row with number entries equal to columns * rows.
The data row will tell the encoder which delta QP value will be assigned to each region.
The included example file will split frames into four regions with the top regions having a delta QP of +5
```
2 2
5 5 0 0
```

The map can contain one ROI frame or many frames (one per encoded frame); the
reader loops back to the start when end of file is reached.  Text (`.txt`) and
binary (`.bin`, two int32 dimensions followed by signed 8-bit offsets) formats
are supported and detected from the file extension.

## ROI rate control example (`roi_rc_example.c`)
`roi_rc_example.c` is a dependency-free C example for the optional `--roi-rc`
mode.  It generates an I420 sequence with a moving high-frequency
face/text-like block, builds a per-frame changing ROI offset map, encodes it
through the real libkvazaar API with `roi_rc` enabled (positive bitrate and
`rc-algorithm=lambda`), and saves the HEVC output together with the
reconstructed (and source) I420 frames.

Build it after running `sh devcheck/build.sh` (which produces
`devcheck/build/libkvazaar.a`):

```sh
cc -std=c99 -Isrc examples/roi_rc_example.c \
    devcheck/build/libkvazaar.a -lm -lpthread \
    -o "$TMPDIR/roi_rc_example"

"$TMPDIR/roi_rc_example" 320 240 24 \
    roi_rc_example.hevc roi_rc_example_rec.yuv roi_rc_example_src.yuv
```

The same mode is available from the command line with
`kvazaar --roi <map.txt> --roi-rc --bitrate <bps> --rc-algorithm lambda ...`
or through the library by setting `kvz_config.roi_rc = 1` /
`config_parse(cfg, "roi-rc", "1")`.  `--roi-rc` is rejected by `encoder_open`
unless `target_bitrate > 0` and `rc_algorithm == KVZ_LAMBDA`; the OBA path is
unchanged.

Unlike the legacy `--roi` delta-QP behavior, roi-rc first solves a whole-frame
per-CTU spatial bit budget `roi_target_bits` from the original frame target
`B`, the original spatial complexity weights, the ROI offsets
(`r_i = 2^(-d_i/6)`) and the effective CTU areas, with symmetric clamps and a
single common scale `c` chosen so the budgets sum to `B`.  The existing
alpha/beta rate model then converts `t_i / p_i` to lambda/QP; the ROI offset is
never added back to QP.  The budget is a *planned* target, not a cap on the
actual bits: the real CABAC bit counts and the final (post-VAQ) lambda are fed
back into the original model training.  When the ROI map is absent or all
offsets are zero, the ordinary lambda rate-control path is used unchanged.

The contract tests for this feature live in `tests/roi_rate_control.c` and are
run with `sh devcheck/target.sh` (`allocation`, `feedback`, `mapping`,
`compatibility` groups).
