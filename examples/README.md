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
## ROI-aware rate control example
`roi_rate_control.c` is a small library example of the `--roi-rc` mode. It
generates a deterministic I420 sequence with a per-frame changing ROI map,
encodes it through the kvazaar library, and writes both the HEVC bitstream
and the reconstructed frames. It is not built by CMake; compile it against
the library, for example:

```
cc -std=c99 -I../src examples/roi_rate_control.c libkvazaar.a -lm -lpthread -o roi_rate_control
./roi_rate_control out.hevc out.yuv
```

`--roi-rc` treats the ROI map as a spatial bit budget for the lambda rate
control model rather than as a direct QP offset. The resulting per-CTU
budget is a planning target, not a cap on the bits a CTU may actually use.
