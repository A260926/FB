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

## ROI rate control example (roi_rc_example.c)

`roi_rc_example.c` is a self-contained library example: it generates an
I420 sequence in memory, attaches a ROI delta QP map that changes every
frame, runs the real Kvazaar encoder with `--roi-rc` enabled and writes
both the HEVC bitstream and the planar I420 reconstruction to disk.

Build it against a static library built with CMake:

```
cc -std=c99 -Isrc examples/roi_rc_example.c \
   devcheck/build/libkvazaar.a -lm -lpthread -o roi_rc_example
./roi_rc_example out.hevc out_rec.yuv
```

With `roi-rc` the ROI map is converted into a per-CTU spatial bit budget
rather than added to the frame QP. The per-CTU budget is a planning
target, not a cap: the bits actually written are measured from the
bitstream and may be higher or lower than the planned value.
 