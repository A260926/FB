# avilib

Library for reading / writing large AVI files, with a simple C API.

In addition to plain frame-by-frame AVI, the writer can produce an
[OpenDML](https://www.jmcgowan.com/odmlff2.pdf) AVI whose video stream is
coded as two interlaced fields per frame. Each frame is still one video
chunk (field 1 immediately followed by field 2, padded only after the whole
chunk), but its OpenDML `AVI_INDEX_2FIELD` standard index records the cut
between the two fields so a caller can address either field directly without
storing the offset out of band.

## Writing two-field video

Field mode is configured before `open`, requires OpenDML, and is set per
video stream. One `aviwriter_write_fields` call writes one frame (one stream
tick); `keyframe` flags the whole frame and the JPEG content is never parsed.

```c
#include "avilib.h"

aviwriter_t *w = aviwriter_create();
aviwriter_openDML(w, 1);                 /* field mode needs OpenDML */
aviwriter_set_field_mode(w, 0, 1);       /* stream 0 is a two-field video */
aviwriter_set_video_props(w, 0, 720, 576, codec, frame_size, 25.0);
/* optional: keep each RIFF/AVIX section small (default is 1 GiB) */
aviwriter_set_max_riff_size(w, 65536);
aviwriter_open(w, "out.avi");

/* field buffers only need to stay valid for the duration of the call */
aviwriter_write_fields(w, 0, field0, len0, field1, len1, /*keyframe=*/1);

aviwriter_close(w);
aviwriter_destroy(w);
```

In field mode the legacy single-field video calls
(`aviwriter_write_frame` / `aviwriter_write_chunk` on that stream) are
rejected; audio chunks and non-field streams keep working as before.

## Reading a single field

```c
avireader_t *r = avireader_create();
avireader_open(r, "out.avi");

int32_t is_field = 0;
avireader_is_field_stream(r, 0, &is_field);

uint8_t buf[1024];
/* returns the number of bytes written for field 0 or 1 of frame idx */
int32_t n = avireader_read_field(r, /*idx=*/3, /*stream=*/0,
                                 /*field=*/1, buf, sizeof(buf));
if (n == AVILIB_ERR_UNSUPPORTED) {
    /* this file has a plain index with no per-field boundary */
} else if (n == AVILIB_ERR_RANGE) {
    /* malformed cut point; caller buffer was not touched */
} else if (n < 0) {
    /* buffer too small: -n is the required capacity, nothing was written */
}
```

`avireader_read_frame` keeps returning the whole, concatenated frame. Files
with only a legacy `idx1` (or a plain 2-DWORD OpenDML index) report
`AVILIB_ERR_UNSUPPORTED` for field reads while whole-frame reads continue to
work. Field indexes are validated (entry width, entry count, base-offset
addition and second-field range); a cut point outside its frame is rejected
and never satisfied from a neighbouring frame, index or padding bytes.

## Index layout

* Standard index of a field stream: 3 DWORDs per entry — whole-frame start,
  whole-frame length (high bit still marks a non-keyframe) and second-field
  offset. Both offsets are relative to the block's single `qwBaseOffset` and
  point at the field payloads.
* Audio and plain video streams keep the usual 2-DWORD entries; entry width,
  group capacity and header reservation are tracked per stream.
* Each field pair adds one video frame and one stream tick, so the super-index
  `dwDuration`, `strh` length and `dmlh` count are never doubled; `avih`
  retains the first RIFF section's video frame count only.
