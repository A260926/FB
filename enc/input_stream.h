/*
Copyright (c) 2015, Cisco Systems
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#if !defined(_INPUT_STREAM_H_)
#define _INPUT_STREAM_H_

/* Streaming input for the encoder (-stream_input 1).
 *
 * The stream is opened exactly once and owned by this object until
 * input_stream_close(); configuration parsing never re-opens it.  The
 * input may be stdin ("-"), a plain file or a FIFO; it is only ever
 * read sequentially (no seeking, no re-opening, no temporary files and
 * no whole-stream caching).  Raw streams carry 8 bit I420 frames whose
 * geometry comes from the command line; streams starting with a
 * YUV4MPEG2 header take width/height/frame rate/pixel format from the
 * header instead (progressive C420jpeg, C420 and little-endian C420p10).
 *
 * Frames are read on demand into a display-order lookahead window of at
 * most num_reorder_pics+2 complete input frames plus two 4096 byte parse
 * buffers, so the encoder can consume them in coding order while the
 * producer is still writing.
 *
 * This header is intentionally self-contained (it is force-included into
 * every translation unit by the task build): only declarations with
 * basic C types, no repo headers.
 */

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct input_stream input_stream_t;

typedef struct
{
  int width;
  int height;
  float frame_rate;
  int subsample;       /* 400, 420, 422 or 444 (stream mode supports 420 from Y4M) */
  int input_bitdepth;  /* bitdepth of the samples in the stream (8 or 10) */
  int frame_bitdepth;  /* bitdepth of the encoder frame buffers (8 or 16) */
  int aspectnum;
  int aspectden;
} input_stream_info_t;

/* Open the input stream once.  "-" reads from stdin, anything else is
   opened as a plain file or FIFO.  The first bytes are probed for a
   YUV4MPEG2 header without consuming them if the stream turns out to be
   raw.  Returns NULL if the stream could not be opened. */
input_stream_t *input_stream_open(const char *path);

/* Wrap an already open file (takes ownership, fclose()d on close).
   Used by the tests to feed the reader from pipes. */
input_stream_t *input_stream_wrap(FILE *file);

/* Nonzero if the stream starts with a YUV4MPEG2 header. */
int input_stream_is_y4m(const input_stream_t *stream);

/* Parse the YUV4MPEG2 header (call only when input_stream_is_y4m()).
   Fields of *info are overridden by the corresponding header tags when
   present; X tags are accepted and ignored.  Returns 0 on success and
   -1 on error (header over 4096 bytes, unknown pixel format, interlaced
   or truncated header); input_stream_error() describes the error. */
int input_stream_parse_header(input_stream_t *stream, input_stream_info_t *info);

/* Finalize the frame geometry and allocate the lookahead window of
   num_slots complete input frames.  Must be called before
   input_stream_ensure().  Returns 0 on success, -1 on error. */
int input_stream_configure(input_stream_t *stream, const input_stream_info_t *info, int bitdepth, int num_slots);

/* Read ahead until display-order frame frame_num sits in the lookahead
   window.  Returns 1 when the frame is available, 0 when the stream
   ended cleanly on a complete-frame boundary first, and -1 on a
   truncated or corrupt stream. */
int input_stream_ensure(input_stream_t *stream, long frame_num);

/* Access an ensured frame still inside the lookahead window, NULL if it
   is not (or no longer) available.  Cast to yuv_frame_t *. */
void *input_stream_frame(input_stream_t *stream, long frame_num);

/* Number of complete frames consumed from the stream so far. */
long input_stream_frames_read(const input_stream_t *stream);

/* Description of the last error (empty string when there is none). */
const char *input_stream_error(const input_stream_t *stream);

void input_stream_close(input_stream_t *stream);

#ifdef __cplusplus
}
#endif

#endif /* _INPUT_STREAM_H_ */
