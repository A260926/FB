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

/*
 * Non-seekable streaming input for Thorenc.
 *
 * A stream_input owns a single byte source (stdin, a FIFO or a regular file)
 * for its whole lifetime.  It parses either raw I420 or YUV4MPEG2 (Y4M)
 * frames incrementally, keeps a bounded display-order look-ahead window and
 * hands complete frames to the encoder in coding order without seeking,
 * reopening the input, spooling to a temporary file or buffering the whole
 * sequence.
 */

#if !defined(_INPUT_STREAM_H_)
#define _INPUT_STREAM_H_

#include <stdio.h>

/* Both are defined elsewhere (enc/mainenc.h and common/types.h).  They are
 * forward declared here so this header pulls in no project headers and stays
 * safe to force-include into every translation unit, including decoders. */
struct enc_params;
struct yuv_frame_t;

/* Maximum length of a Y4M header line or per-frame FRAME marker, including
 * the terminating newline. */
#define STREAM_PARSE_LIMIT 4096

typedef enum
{
  STREAM_OK = 0,        /* The requested frame is held in the window */
  STREAM_EOF,           /* Clean end of stream on a frame boundary */
  STREAM_ERROR,         /* Malformed or truncated input, see stderr */
  STREAM_NEED_DATA      /* The producer has not delivered enough bytes yet */
} stream_status_t;

typedef struct stream_input stream_input_t;

/* Open the byte source named by params->infilestr ("-" means stdin) and parse
 * any leading Y4M header.  For Y4M input the geometry, frame rate and pixel
 * format are taken from the header and written back into params before any
 * encoder picture is allocated; raw input keeps the command line geometry.
 * Returns NULL (after reporting the error) on failure.  The configuration
 * parser must not have opened this input separately. */
stream_input_t *stream_input_open(struct enc_params *params);

/* Make sure the complete input frame with the given absolute display order
 * number is held in the look-ahead window.  Frames before params->skip are
 * consumed and discarded internally.  Blocks while the producer is still
 * connected, reading headers and pixel planes in small chunks.  Returns:
 *   STREAM_OK    - the frame is available, see stream_input_frame()
 *   STREAM_EOF   - clean EOF on a complete frame boundary before this frame
 *   STREAM_ERROR - truncated plane/FRAME line/header or unsupported format
 */
stream_status_t stream_input_prepare(stream_input_t *s, int display_num);

/* Return the held frame for display_num (only valid after STREAM_OK).  The
 * picture stays owned by the stream and must be released with
 * stream_input_release() once the encoder is done with it. */
struct yuv_frame_t *stream_input_frame(stream_input_t *s, int display_num);

/* Mark a previously prepared frame as no longer needed by the encoder, so its
 * window slot can be reused for incoming frames. */
void stream_input_release(stream_input_t *s, int display_num);

/* Number of complete input frames currently held in the look-ahead window. */
int stream_input_buffered_frames(const stream_input_t *s);

/* Release all resources, including the owned byte source. */
void stream_input_close(stream_input_t *s);

#endif /* _INPUT_STREAM_H_ */
