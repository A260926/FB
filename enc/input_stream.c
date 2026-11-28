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
 * Non-seekable streaming input implementation.  See input_stream.h.
 *
 * All byte movement goes through one file descriptor owned by this module.
 * The only scratch memory outside the bounded look-ahead window are two
 * STREAM_PARSE_LIMIT byte buffers used to absorb chunked arrivals and assemble
 * Y4M text lines; pixel planes are read straight into the window's
 * yuv_frame_t storage.
 */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#include "global.h"
#include "mainenc.h"
#include "common_frame.h"
#include "simd.h"
#include "input_stream.h"

typedef void (*create_frame_fn)(yuv_frame_t *frame, int width, int height,
                                int sub, int pad_hor, int pad_ver,
                                int bitdepth, int input_bitdepth);
typedef void (*close_frame_fn)(yuv_frame_t *frame);

typedef struct
{
  yuv_frame_t frame;
  int valid;
  int display_num;
} stream_slot_t;

struct stream_input
{
  int fd;
  int close_fd;
  int is_y4m;
  enc_params *params;

  int width;
  int height;
  int cwidth;
  int cheight;
  int bpp;                      /* bytes per source sample */

  create_frame_fn create_frame;
  close_frame_fn close_frame;

  int window_size;              /* num_reorder_pics + 2 slots */
  stream_slot_t *slots;
  int next_display;            /* display number of the next frame to read */

  /* Two bounded parsing buffers. */
  uint8_t linebuf[STREAM_PARSE_LIMIT];
  uint8_t parsebuf[STREAM_PARSE_LIMIT];
  int parse_len;
  int parse_pos;

  int eof;
  int error;
};

/* Refill the chunk buffer from the descriptor.  Returns the number of new
 * bytes, 0 on end of stream, -1 on error. */
static int stream_fill(stream_input_t *s)
{
  ssize_t n;
  if (s->parse_pos < s->parse_len)
    return s->parse_len - s->parse_pos;
  s->parse_pos = 0;
  s->parse_len = 0;
  do {
    n = read(s->fd, s->parsebuf, sizeof(s->parsebuf));
  } while (n < 0 && errno == EINTR);
  if (n < 0) {
    fprintf(stderr, "stream_input: read error: %s\n", strerror(errno));
    s->error = 1;
    return -1;
  }
  s->parse_len = (int)n;
  if (n == 0)
    s->eof = 1;
  return (int)n;
}

/* Make sure at least want bytes are buffered (compact first).  Returns 1 when
 * they are available, 0 on EOF before that, -1 on error. */
static int stream_ensure(stream_input_t *s, int want)
{
  if (s->parse_len - s->parse_pos >= want)
    return 1;
  if (s->parse_pos > 0) {
    memmove(s->parsebuf, s->parsebuf + s->parse_pos,
            (size_t)(s->parse_len - s->parse_pos));
    s->parse_len -= s->parse_pos;
    s->parse_pos = 0;
  }
  while (s->parse_len < want && !s->eof) {
    ssize_t n;
    do {
      n = read(s->fd, s->parsebuf + s->parse_len,
               sizeof(s->parsebuf) - (size_t)s->parse_len);
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
      fprintf(stderr, "stream_input: read error: %s\n", strerror(errno));
      s->error = 1;
      return -1;
    }
    if (n == 0)
      s->eof = 1;
    s->parse_len += (int)n;
  }
  return s->parse_len >= want ? 1 : 0;
}

/* Assemble one newline-terminated text line (Y4M header or FRAME marker) into
 * linebuf.  Returns 1 on success, 0 on clean EOF before any byte, -1 on a
 * line longer than STREAM_PARSE_LIMIT or a read error. */
static int stream_read_line(stream_input_t *s)
{
  int len = 0;
  for (;;) {
    if (s->parse_pos >= s->parse_len) {
      int r = stream_fill(s);
      if (r < 0)
        return -1;
      if (r == 0)
        return len == 0 ? 0 : -1;       /* EOF in the middle of a line */
    }
    while (s->parse_pos < s->parse_len) {
      uint8_t c = s->parsebuf[s->parse_pos++];
      if (c == '\n') {
        s->linebuf[len] = 0;
        return 1;
      }
      if (len >= STREAM_PARSE_LIMIT - 1) {
        fprintf(stderr, "stream_input: Y4M line exceeds %d bytes\n",
                STREAM_PARSE_LIMIT);
        s->error = 1;
        return -1;
      }
      s->linebuf[len++] = c;
    }
  }
}

/* Read exactly len bytes into dst, transparently draining buffered chunks and
 * waiting for more data.  Returns 1 on success, 0 on clean EOF before any
 * byte, -1 on a short read (truncated plane) or error. */
static int stream_read_bytes(stream_input_t *s, uint8_t *dst, long len)
{
  long done = 0;
  while (done < len) {
    if (s->parse_pos < s->parse_len) {
      int avail = s->parse_len - s->parse_pos;
      long take = (long)avail < len - done ? (long)avail : len - done;
      memcpy(dst + done, s->parsebuf + s->parse_pos, (size_t)take);
      s->parse_pos += (int)take;
      done += take;
      continue;
    }
    ssize_t n;
    do {
      n = read(s->fd, dst + done, (size_t)(len - done));
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
      fprintf(stderr, "stream_input: read error: %s\n", strerror(errno));
      s->error = 1;
      return -1;
    }
    if (n == 0) {
      s->eof = 1;
      if (done == 0)
        return 0;
      fprintf(stderr, "stream_input: truncated frame, %ld of %ld plane bytes missing\n",
              len - done, len);
      s->error = 1;
      return -1;
    }
    done += n;
  }
  return 1;
}

/* Match the bit-depth conversion performed by read_yuv_frame_hbd so that raw
 * and Y4M 10-bit streaming input is pixel-identical to the seekable path. */
static void convert_plane_hbd(uint16_t *p, int rows, int stride, int width,
                              int bitdepth, int input_bitdepth)
{
  int frame_bitdepth = (int)sizeof(uint16_t) * 8;
  if (input_bitdepth == bitdepth && !(frame_bitdepth == 16 && bitdepth == 8))
    return;
  int round = bitdepth > input_bitdepth - 1 ?
              1 << (bitdepth - input_bitdepth - 1) : 0;
  for (int i = 0; i < rows; ++i) {
    uint16_t *row = p + i * stride;
    for (int j = width - 1; j >= 0; --j) {
      row[j] = (uint16_t)(input_bitdepth == 8 ?
                          ((uint8_t *)row)[j] << (bitdepth - input_bitdepth) :
                          (bitdepth > input_bitdepth ?
                           row[j] << (bitdepth - input_bitdepth) :
                           (row[j] + round) >> (input_bitdepth - bitdepth)));
    }
  }
}

/* Parse the YUV4MPEG2 header line and update params before any encoder picture
 * is allocated. */
static int parse_y4m_header(stream_input_t *s, enc_params *params)
{
  int have_w = 0, have_h = 0;
  int rate_num = 0, rate_den = 0;
  int subsample = 420;
  int input_bitdepth = 8;

  if (strncmp((char *)s->linebuf, "YUV4MPEG2", 9) != 0) {
    fprintf(stderr, "stream_input: invalid Y4M magic\n");
    return -1;
  }

  char *p = (char *)s->linebuf + 9;
  while (*p == ' ')
    p++;
  while (*p) {
    char *tok = p;
    while (*p && *p != ' ')
      p++;
    if (*p == ' ')
      *p++ = 0;
    switch (tok[0]) {
    case 'W':
      params->width = (unsigned int)atoi(tok + 1);
      have_w = 1;
      break;
    case 'H':
      params->height = (unsigned int)atoi(tok + 1);
      have_h = 1;
      break;
    case 'F':
      if (sscanf(tok + 1, "%d:%d", &rate_num, &rate_den) != 2 ||
          rate_num <= 0 || rate_den <= 0) {
        fprintf(stderr, "stream_input: invalid Y4M frame rate '%s'\n", tok);
        return -1;
      }
      break;
    case 'I':
      if (tok[1] != 'p') {
        fprintf(stderr, "stream_input: interlaced Y4M input is not supported\n");
        return -1;
      }
      break;
    case 'C':
      if (!strcmp(tok + 1, "420jpeg") || !strcmp(tok + 1, "420")) {
        subsample = 420;
        input_bitdepth = 8;
      } else if (!strcmp(tok + 1, "420p10")) {
        subsample = 420;
        input_bitdepth = 10;
      } else {
        fprintf(stderr, "stream_input: unsupported Y4M pixel format '%s'\n", tok);
        return -1;
      }
      break;
    case 'X':
      /* Application specific extension tag: ignored. */
      break;
    default:
      /* Unknown informational tags (aspect ratio, colour space, ...) are
       * ignored the same way the seekable parser ignores them. */
      break;
    }
    while (*p == ' ')
      p++;
  }

  if (!have_w || !have_h || params->width == 0 || params->height == 0) {
    fprintf(stderr, "stream_input: Y4M header missing width/height\n");
    return -1;
  }
  if (rate_num > 0)
    params->frame_rate = (float)rate_num / (float)rate_den;
  params->subsample = subsample;
  params->input_bitdepth = input_bitdepth;
  if (input_bitdepth > 8)
    params->frame_bitdepth = 16;
  /* The stream parser consumes all framing itself. */
  params->file_headerlen = 0;
  params->frame_headerlen = 0;
  return 0;
}

/* Read one plane row by row into a strided yuv_frame_t plane, matching the
 * layout filled by read_yuv_frame().  Frame strides are counted in samples,
 * so the byte offset between rows is stride*bpp regardless of this TU's
 * SAMPLE width.  Returns 1 on success, 0 on clean EOF before any byte, -1 on
 * a short read (truncated plane) or error. */
static int stream_read_plane(stream_input_t *s, SAMPLE *dst, int rows,
                             int stride, int width)
{
  long row_bytes = (long)width * s->bpp;
  uint8_t *base = (uint8_t *)dst;
  long row_stride_bytes = (long)stride * s->bpp;
  for (int i = 0; i < rows; ++i) {
    int r = stream_read_bytes(s, base + (long)i * row_stride_bytes,
                              row_bytes);
    if (r <= 0)
      return r;
  }
  return 1;
}

/* Read one complete input frame into slot, including any Y4M FRAME marker.
 * Returns 1 on success, 0 on clean EOF at a frame boundary, -1 on error. */
static int read_one_frame(stream_input_t *s, stream_slot_t *slot)
{
  yuv_frame_t *f = &slot->frame;

  if (s->is_y4m) {
    int r = stream_read_line(s);
    if (r <= 0)
      return r;                       /* 0 = clean EOF, -1 = error */
    if (strncmp((char *)s->linebuf, "FRAME", 5) != 0) {
      fprintf(stderr, "stream_input: expected FRAME marker, got '%.32s'\n",
              s->linebuf);
      s->error = 1;
      return -1;
    }
  }

  int r = stream_read_plane(s, f->y, f->height, f->stride_y, f->width);
  if (r <= 0)
    return r;
  r = stream_read_plane(s, f->u, s->cheight, f->stride_c, s->cwidth);
  if (r <= 0)
    return r;
  r = stream_read_plane(s, f->v, s->cheight, f->stride_c, s->cwidth);
  if (r <= 0)
    return r;

  if (s->bpp == 2) {
    convert_plane_hbd((uint16_t *)f->y, f->height, f->stride_y, f->width,
                      f->bitdepth, f->input_bitdepth);
    convert_plane_hbd((uint16_t *)f->u, s->cheight, f->stride_c, s->cwidth,
                      f->bitdepth, f->input_bitdepth);
    convert_plane_hbd((uint16_t *)f->v, s->cheight, f->stride_c, s->cwidth,
                      f->bitdepth, f->input_bitdepth);
  }
  return 1;
}

stream_input_t *stream_input_open(enc_params *params)
{
  if (params->infilestr == NULL) {
    fprintf(stderr, "stream_input: no input file specified\n");
    return NULL;
  }

  stream_input_t *s = (stream_input_t *)calloc(1, sizeof(*s));
  if (s == NULL) {
    fprintf(stderr, "stream_input: memory allocation failed\n");
    return NULL;
  }
  s->params = params;

  if (!strcmp(params->infilestr, "-")) {
    s->fd = STDIN_FILENO;
    s->close_fd = 0;
  } else {
    s->fd = open(params->infilestr, O_RDONLY);
    if (s->fd < 0) {
      fprintf(stderr, "stream_input: cannot open %s: %s\n",
              params->infilestr, strerror(errno));
      free(s);
      return NULL;
    }
    s->close_fd = 1;
  }

  /* Peek the first buffered bytes without consuming them: a raw I420 stream
   * must not lose its first pixel to format probing.  Refill until the magic
   * can be decided or the producer closes the stream. */
  int probe = stream_ensure(s, 9);
  if (probe < 0) {
    if (s->close_fd)
      close(s->fd);
    free(s);
    return NULL;
  }
  if (probe == 0 && s->parse_len == 0) {
    fprintf(stderr, "stream_input: empty input stream\n");
    if (s->close_fd)
      close(s->fd);
    free(s);
    return NULL;
  }

  if (s->parse_len - s->parse_pos >= 9 &&
      !memcmp(s->parsebuf + s->parse_pos, "YUV4MPEG2", 9)) {
    int r = stream_read_line(s);
    if (r <= 0 || parse_y4m_header(s, params) != 0) {
      if (r == 0)
        fprintf(stderr, "stream_input: truncated Y4M header\n");
      if (s->close_fd)
        close(s->fd);
      free(s);
      return NULL;
    }
    s->is_y4m = 1;
  }

  if (params->subsample != 420) {
    fprintf(stderr, "stream_input: only I420 input is supported\n");
    if (s->close_fd)
      close(s->fd);
    free(s);
    return NULL;
  }

  s->width = (int)params->width;
  s->height = (int)params->height;
  s->cwidth = s->width >> 1;
  s->cheight = s->height >> 1;
  s->bpp = 1 + (params->input_bitdepth > 8);
  s->create_frame = params->frame_bitdepth > 8 ?
                    create_yuv_frame_hbd : create_yuv_frame_lbd;
  s->close_frame = params->frame_bitdepth > 8 ?
                   close_yuv_frame_hbd : close_yuv_frame_lbd;

  /* num_reorder_pics is one of 0, 1, 3, 7, 15 in streaming mode; the window
   * holds the full coding-order look-ahead plus one spare slot. */
  s->window_size = params->num_reorder_pics + 2;
  s->slots = (stream_slot_t *)calloc((size_t)s->window_size, sizeof(*s->slots));
  if (s->slots == NULL) {
    fprintf(stderr, "stream_input: memory allocation failed\n");
    if (s->close_fd)
      close(s->fd);
    free(s);
    return NULL;
  }
  for (int i = 0; i < s->window_size; ++i) {
    s->create_frame(&s->slots[i].frame, s->width, s->height,
                    params->subsample, 0, 0,
                    params->bitdepth, params->input_bitdepth);
    s->slots[i].valid = 0;
    s->slots[i].display_num = -1;
  }
  s->next_display = 0;
  return s;
}

stream_status_t stream_input_prepare(stream_input_t *s, int display_num)
{
  if (s->error)
    return STREAM_ERROR;

  int idx = display_num % s->window_size;
  if (s->slots[idx].valid && s->slots[idx].display_num == display_num)
    return STREAM_OK;

  /* Pull frames in display order until the requested one is held.  Frames
   * before params->skip are consumed and discarded immediately. */
  while (s->next_display <= display_num) {
    int j = s->next_display % s->window_size;
    stream_slot_t *target = &s->slots[j];
    if (target->valid) {
      fprintf(stderr, "stream_input: look-ahead window of %d frames exceeded\n",
              s->window_size);
      s->error = 1;
      return STREAM_ERROR;
    }
    int r = read_one_frame(s, target);
    if (r == 0)
      return STREAM_EOF;
    if (r < 0)
      return STREAM_ERROR;
    target->display_num = s->next_display++;
    target->valid = target->display_num >= s->params->skip;
  }

  if (s->slots[idx].valid && s->slots[idx].display_num == display_num)
    return STREAM_OK;
  fprintf(stderr, "stream_input: internal window error for frame %d\n",
          display_num);
  s->error = 1;
  return STREAM_ERROR;
}

yuv_frame_t *stream_input_frame(stream_input_t *s, int display_num)
{
  int idx = display_num % s->window_size;
  stream_slot_t *slot = &s->slots[idx];
  if (!slot->valid || slot->display_num != display_num)
    return NULL;
  return &slot->frame;
}

void stream_input_release(stream_input_t *s, int display_num)
{
  int idx = display_num % s->window_size;
  stream_slot_t *slot = &s->slots[idx];
  if (slot->valid && slot->display_num == display_num)
    slot->valid = 0;
}

int stream_input_buffered_frames(const stream_input_t *s)
{
  int n = 0;
  for (int i = 0; i < s->window_size; ++i)
    n += s->slots[i].valid;
  return n;
}

void stream_input_close(stream_input_t *s)
{
  if (s == NULL)
    return;
  if (s->slots != NULL) {
    for (int i = 0; i < s->window_size; ++i)
      s->close_frame(&s->slots[i].frame);
    free(s->slots);
  }
  if (s->close_fd)
    close(s->fd);
  free(s);
}
