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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "input_stream.h"
#include "types.h"
#include "common_frame.h"

/* The two parse buffers allowed on top of the lookahead frames: one
   pushback buffer for the bytes probed while detecting the stream type
   (they are pixel data for raw streams) and one line assembly buffer
   for the Y4M header and the per-frame FRAME markers. */
#define INPUT_STREAM_PARSE_BUF 4096

#define Y4M_MAGIC "YUV4MPEG2"
#define Y4M_MAGIC_LEN 9

struct input_stream
{
  FILE *file;
  int close_file;
  int y4m;
  int header_done;

  unsigned char pending[INPUT_STREAM_PARSE_BUF]; /* probed bytes not yet consumed */
  size_t pending_len;
  size_t pending_off;
  unsigned char line[INPUT_STREAM_PARSE_BUF];    /* header / FRAME line assembly */
  size_t line_len;

  /* Frame geometry, valid after input_stream_configure() */
  int width;
  int height;
  int subsample;
  int bitdepth;
  int input_bitdepth;
  int frame_bitdepth;

  /* Display-order lookahead window: num_slots complete input frames,
     frame f lives in slot f % num_slots. */
  int num_slots;
  yuv_frame_t *slots;
  long next_read;  /* display-order index of the next frame to read */
  int eof;         /* stream ended cleanly on a complete-frame boundary */

  int error;
  char error_msg[160];
};

static int set_error(input_stream_t *stream, const char *msg)
{
  if (!stream->error)
  {
    stream->error = 1;
    snprintf(stream->error_msg, sizeof(stream->error_msg), "%s", msg);
  }
  return -1;
}

/* Read exactly n bytes, honouring the probed pushback bytes first.
   Returns 1 on success, 0 on clean EOF before the first byte and -1 on
   EOF after a partial read.  Never reads past n, so a producer that
   keeps the stream open is never over-consumed. */
static int read_exact(input_stream_t *stream, unsigned char *dst, size_t n)
{
  size_t got = 0;
  while (got < n && stream->pending_off < stream->pending_len)
  {
    size_t take = stream->pending_len - stream->pending_off;
    if (take > n - got)
      take = n - got;
    memcpy(dst + got, stream->pending + stream->pending_off, take);
    stream->pending_off += take;
    got += take;
  }
  while (got < n)
  {
    size_t r = fread(dst + got, 1, n - got, stream->file);
    if (r == 0)
      return got ? -1 : 0;
    got += r;
  }
  return 1;
}

/* Read one '\n'-terminated line into the parse buffer.  Returns 1 on a
   complete line, 0 on clean EOF before any byte, -1 on EOF in the
   middle of a line and -2 when the line exceeds the parse buffer. */
static int read_line(input_stream_t *stream)
{
  size_t len = 0;
  for (;;)
  {
    int c;
    if (stream->pending_off < stream->pending_len)
      c = stream->pending[stream->pending_off++];
    else
    {
      c = fgetc(stream->file);
      if (c == EOF)
      {
        stream->line_len = len;
        return len ? -1 : 0;
      }
    }
    if (len >= sizeof(stream->line))
    {
      stream->line_len = len;
      return -2;
    }
    stream->line[len++] = (unsigned char)c;
    if (c == '\n')
      break;
  }
  stream->line_len = len;
  return 1;
}

static input_stream_t *stream_alloc(FILE *file, int close_file)
{
  input_stream_t *stream = (input_stream_t *)calloc(1, sizeof(input_stream_t));
  if (stream == NULL)
  {
    if (close_file)
      fclose(file);
    return NULL;
  }
  stream->file = file;
  stream->close_file = close_file;
  return stream;
}

/* Probe the first bytes for the YUV4MPEG2 magic.  The probed bytes stay
   in the pushback buffer so a raw stream loses none of its pixels. */
static void probe_stream_type(input_stream_t *stream)
{
  while (stream->pending_len < Y4M_MAGIC_LEN + 1)
  {
    size_t r = fread(stream->pending + stream->pending_len, 1,
                     Y4M_MAGIC_LEN + 1 - stream->pending_len, stream->file);
    if (r == 0)
      break;
    stream->pending_len += r;
  }
  stream->y4m = stream->pending_len >= Y4M_MAGIC_LEN + 1 &&
                memcmp(stream->pending, Y4M_MAGIC, Y4M_MAGIC_LEN) == 0 &&
                (stream->pending[Y4M_MAGIC_LEN] == ' ' || stream->pending[Y4M_MAGIC_LEN] == '\n');
}

input_stream_t *input_stream_open(const char *path)
{
  input_stream_t *stream;
  FILE *file;
  int close_file = 1;

  if (path == NULL)
    return NULL;
  if (strcmp(path, "-") == 0)
  {
    file = stdin;
    close_file = 0;
  }
  else
  {
    file = fopen(path, "rb");
    if (file == NULL)
      return NULL;
  }
  stream = stream_alloc(file, close_file);
  if (stream)
    probe_stream_type(stream);
  return stream;
}

input_stream_t *input_stream_wrap(FILE *file)
{
  input_stream_t *stream;
  if (file == NULL)
    return NULL;
  stream = stream_alloc(file, 1);
  if (stream)
    probe_stream_type(stream);
  return stream;
}

int input_stream_is_y4m(const input_stream_t *stream)
{
  return stream ? stream->y4m : 0;
}

static long tag_value(const char *line, size_t *pos, size_t len)
{
  char *end;
  long v = strtol(line + *pos, &end, 10);
  (void)len;
  *pos = (size_t)(end - line);
  return v;
}

static void skip_tag(const char *line, size_t *pos, size_t len)
{
  while (*pos < len && line[*pos] != ' ')
    (*pos)++;
}

int input_stream_parse_header(input_stream_t *stream, input_stream_info_t *info)
{
  char *line;
  size_t len, pos;
  int rc;

  if (stream == NULL || info == NULL)
    return -1;
  if (!stream->y4m)
    return set_error(stream, "Input stream is not YUV4MPEG2");
  if (stream->header_done)
    return 0;

  rc = read_line(stream);
  if (rc == -2)
    return set_error(stream, "Y4M header exceeds 4096 bytes");
  if (rc <= 0)
    return set_error(stream, "Truncated Y4M header");

  line = (char *)stream->line;
  len = stream->line_len;
  /* read_line() only completes on '\n'; strip it and NUL-terminate */
  line[--len] = '\0';

  pos = Y4M_MAGIC_LEN;
  while (pos < len)
  {
    char tag;
    if (line[pos] == ' ')
    {
      pos++;
      continue;
    }
    tag = line[pos++];
    switch (tag)
    {
    case 'W':
      info->width = (int)tag_value(line, &pos, len);
      break;
    case 'H':
      info->height = (int)tag_value(line, &pos, len);
      break;
    case 'F': {
      long num = tag_value(line, &pos, len);
      long den;
      if (pos < len && line[pos] == ':')
        pos++;
      den = tag_value(line, &pos, len);
      if (den != 0)
        info->frame_rate = (float)num / (float)den;
      break;
    }
    case 'I':
      if (pos >= len || line[pos] != 'p')
        return set_error(stream, "Only progressive Y4M input is supported");
      skip_tag(line, &pos, len);
      break;
    case 'C': {
      size_t start = pos;
      size_t tlen;
      skip_tag(line, &pos, len);
      tlen = pos - start;
      if (tlen == 3 && memcmp(line + start, "420", 3) == 0)
      {
        info->subsample = 420;
        info->input_bitdepth = 8;
      }
      else if (tlen == 7 && memcmp(line + start, "420jpeg", 7) == 0)
      {
        info->subsample = 420;
        info->input_bitdepth = 8;
      }
      else if (tlen == 6 && memcmp(line + start, "420p10", 6) == 0)
      {
        info->subsample = 420;
        info->input_bitdepth = 10;
        info->frame_bitdepth = 16;
      }
      else
      {
        return set_error(stream, "Unsupported Y4M pixel format (expected C420, C420jpeg or C420p10)");
      }
      break;
    }
    case 'A':
      info->aspectnum = (int)tag_value(line, &pos, len);
      if (pos < len && line[pos] == ':')
        pos++;
      info->aspectden = (int)tag_value(line, &pos, len);
      break;
    case 'X':
    default:
      /* X extensions (and anything unknown) are ignored */
      skip_tag(line, &pos, len);
      break;
    }
  }
  stream->header_done = 1;
  return 0;
}

int input_stream_configure(input_stream_t *stream, const input_stream_info_t *info, int bitdepth, int num_slots)
{
  int r;

  if (stream == NULL || info == NULL)
    return -1;
  if (stream->slots != NULL)
    return set_error(stream, "Input stream is already configured");
  if (info->width <= 0 || info->height <= 0)
    return set_error(stream, "Invalid frame size for input stream");
  if (info->input_bitdepth > 8 && info->frame_bitdepth != 16)
    return set_error(stream, "Input bitdepth above 8 requires 16 bit frame buffers");
  if (num_slots < 1)
    return set_error(stream, "Invalid lookahead window size");

  stream->width = info->width;
  stream->height = info->height;
  stream->subsample = info->subsample;
  stream->bitdepth = bitdepth;
  stream->input_bitdepth = info->input_bitdepth;
  stream->frame_bitdepth = info->frame_bitdepth;
  stream->num_slots = num_slots;

  stream->slots = (yuv_frame_t *)calloc((size_t)num_slots, sizeof(yuv_frame_t));
  if (stream->slots == NULL)
    return set_error(stream, "Memory allocation failed");
  for (r = 0; r < num_slots; r++)
  {
    if (stream->frame_bitdepth == 8)
      create_yuv_frame_lbd(&stream->slots[r], stream->width, stream->height, stream->subsample, 0, 0,
                           stream->bitdepth, stream->input_bitdepth);
    else
      create_yuv_frame_hbd(&stream->slots[r], stream->width, stream->height, stream->subsample, 0, 0,
                           stream->bitdepth, stream->input_bitdepth);
  }
  return 0;
}

/* Sample format conversion, mirroring read_yuv_frame() in
   common/common_frame.c so stream input and seekable input produce
   identical frames. */
static void convert_row(input_stream_t *stream, unsigned char *row, int n)
{
  const int bitdepth = stream->bitdepth;
  const int input_bitdepth = stream->input_bitdepth;
  const int frame_is16 = stream->frame_bitdepth == 16;
  /* Same rounding as read_yuv_frame(); round is only used when
     bitdepth < input_bitdepth, so keep the shift well defined. */
  const int round = bitdepth > input_bitdepth ? 1 << (bitdepth - input_bitdepth - 1) : 0;
  int j;

  if (!(input_bitdepth != bitdepth || (frame_is16 && bitdepth == 8)))
    return;

  if (frame_is16)
  {
    uint16_t *y = (uint16_t *)row;
    for (j = n - 1; j >= 0; j--)
      y[j] = input_bitdepth == 8 ?
        (uint16_t)(((uint8_t *)y)[j] << (bitdepth - input_bitdepth)) :
        (bitdepth > input_bitdepth ?
          (uint16_t)(y[j] << (bitdepth - input_bitdepth)) :
          (uint16_t)((y[j] + round) >> (input_bitdepth - bitdepth)));
  }
  else
  {
    uint8_t *y = row;
    for (j = n - 1; j >= 0; j--)
      y[j] = input_bitdepth == 8 ?
        (uint8_t)(((uint8_t *)y)[j] << (bitdepth - input_bitdepth)) :
        (bitdepth > input_bitdepth ?
          (uint8_t)(y[j] << (bitdepth - input_bitdepth)) :
          (uint8_t)((y[j] + round) >> (input_bitdepth - bitdepth)));
  }
}

/* Fill one plane row by row.  Returns 1 on success, 0 on clean EOF
   before the first byte of the first row (only when allowed) and -1 on
   a truncated plane. */
static int fill_plane(input_stream_t *stream, unsigned char *plane, int rows, int read_cols,
                      int convert_cols, int stride, int allow_clean_eof)
{
  const int sample_bytes = stream->frame_bitdepth > 8 ? 2 : 1;
  const int in_bytes = 1 + (stream->input_bitdepth > 8);
  int i, j;

  for (i = 0; i < rows; i++)
  {
    unsigned char *row = plane + (size_t)i * (size_t)stride * (size_t)sample_bytes;
    int rc = read_exact(stream, row, (size_t)read_cols * (size_t)in_bytes);
    if (rc != 1)
    {
      if (rc == 0 && allow_clean_eof && i == 0)
        return 0;
      return -1;
    }
    if (stream->subsample == 422)
    {
      if (sample_bytes == 2)
      {
        uint16_t *s = (uint16_t *)row;
        for (j = convert_cols - 1; j >= 0; j--)
          s[j] = s[j >> 1];
      }
      else
      {
        for (j = convert_cols - 1; j >= 0; j--)
          row[j] = row[j >> 1];
      }
    }
    convert_row(stream, row, convert_cols);
  }
  return 1;
}

/* Fill one complete frame.  Returns 1 on success, 0 on clean EOF at the
   frame boundary and -1 on a truncated frame. */
static int fill_frame(input_stream_t *stream, yuv_frame_t *frame)
{
  const int sub = frame->sub;
  const int wsub = sub || frame->subsample == 422;
  const int width = frame->width;
  const int height = frame->height;
  int rc;

  rc = fill_plane(stream, (unsigned char *)frame->y, height, width, width, frame->stride_y, 1);
  if (rc != 1)
    return rc;
  if (frame->subsample == 400)
    return 1;
  rc = fill_plane(stream, (unsigned char *)frame->u, height >> sub, width >> wsub, width >> sub, frame->stride_c, 0);
  if (rc != 1)
    return -1;
  rc = fill_plane(stream, (unsigned char *)frame->v, height >> sub, width >> wsub, width >> sub, frame->stride_c, 0);
  if (rc != 1)
    return -1;
  return 1;
}

/* Read the next complete frame into a window slot.  Returns 1 on
   success, 0 on clean end of stream at a frame boundary and -1 on a
   truncated or corrupt stream. */
static int read_one_frame(input_stream_t *stream, int slot)
{
  if (stream->y4m)
  {
    int rc = read_line(stream);
    if (rc == 0)
      return 0; /* clean end of stream between frames */
    if (rc == -2)
      return set_error(stream, "Y4M FRAME line exceeds 4096 bytes");
    if (rc < 0)
      return set_error(stream, "Truncated Y4M FRAME line");
    /* FRAME followed by optional free-form tags up to the newline */
    if (stream->line_len < 6 || memcmp(stream->line, "FRAME", 5) != 0 ||
        (stream->line[5] != '\n' && stream->line[5] != ' '))
      return set_error(stream, "Corrupt Y4M stream: expected FRAME marker");
    if (fill_frame(stream, &stream->slots[slot]) != 1)
      return set_error(stream, "Truncated input: incomplete Y4M frame");
  }
  else
  {
    int rc = fill_frame(stream, &stream->slots[slot]);
    if (rc == 0)
      return 0; /* clean end of stream on a complete-frame boundary */
    if (rc < 0)
      return set_error(stream, "Truncated input: incomplete frame");
  }
  return 1;
}

int input_stream_ensure(input_stream_t *stream, long frame_num)
{
  if (stream == NULL || stream->error)
    return -1;
  if (stream->slots == NULL)
    return set_error(stream, "Input stream is not configured");
  if (frame_num < 0)
    return 1;
  while (stream->next_read <= frame_num && !stream->eof)
  {
    int rc = read_one_frame(stream, (int)(stream->next_read % stream->num_slots));
    if (rc < 0)
      return -1;
    if (rc == 0)
      stream->eof = 1;
    else
      stream->next_read++;
  }
  return frame_num < stream->next_read ? 1 : 0;
}

void *input_stream_frame(input_stream_t *stream, long frame_num)
{
  if (stream == NULL || stream->slots == NULL || frame_num < 0)
    return NULL;
  if (frame_num >= stream->next_read || frame_num < stream->next_read - stream->num_slots)
    return NULL;
  return &stream->slots[frame_num % stream->num_slots];
}

long input_stream_frames_read(const input_stream_t *stream)
{
  return stream ? stream->next_read : 0;
}

const char *input_stream_error(const input_stream_t *stream)
{
  return stream ? stream->error_msg : "invalid input stream";
}

void input_stream_close(input_stream_t *stream)
{
  int r;
  if (stream == NULL)
    return;
  if (stream->slots)
  {
    for (r = 0; r < stream->num_slots; r++)
    {
      if (stream->frame_bitdepth == 8)
        close_yuv_frame_lbd(&stream->slots[r]);
      else
        close_yuv_frame_hbd(&stream->slots[r]);
    }
    free(stream->slots);
  }
  if (stream->file && stream->close_file)
    fclose(stream->file);
  free(stream);
}
