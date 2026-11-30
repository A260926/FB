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

#include "roi.h"

#define ROI_CELL_SIZE 16
#define ROI_MAX_QP 51
#define ROI_TAG "THOR_ROI_V1"

struct thor_roi {
  int width;
  int height;
  int frames;
  int cells_x;
  int cells_y;
  unsigned char *qp; /* frames * cells_y * cells_x */
};

static int is_space(int c)
{
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

static int is_digit(int c)
{
  return c >= '0' && c <= '9';
}

/* Read the next non-space character, returning -1 at end of file. */
static int skip_space(FILE *f)
{
  int c;
  while ((c = fgetc(f)) != EOF && is_space(c))
    ;
  return c;
}

/* Read a decimal integer token.  The first character is already consumed and
 * supplied in c.  Returns 0 on success, negative on malformed input or
 * overflow.  *next receives the first character after the number. */
static int read_int(FILE *f, int c, long *value, int *next)
{
  long v = 0;
  int digits = 0;
  while (is_digit(c)) {
    if (v > (long)0x7fffffff / 10)
      return -1;
    v = v * 10 + (c - '0');
    digits++;
    c = fgetc(f);
  }
  if (!digits)
    return -1;
  *value = v;
  *next = c;
  return 0;
}

int thor_roi_load(const char *path, int width, int height, int frames, thor_roi_t **out)
{
  FILE *f;
  thor_roi_t *roi;
  int c;
  long w, h, nf;
  int next;
  long total;
  long i;

  if (out == NULL)
    return -1;
  *out = NULL;
  if (path == NULL || width <= 0 || height <= 0 || frames <= 0)
    return -1;

  /* Width, height and frame count must map onto a well-defined cell grid and
   * the picture must be a multiple of 8 (the codec block granularity). */
  if (width % 8 != 0 || height % 8 != 0)
    return -1;
  if (width > 65535 || height > 65535 || frames > 1000000)
    return -1;

  f = fopen(path, "rb");
  if (f == NULL)
    return -1;

  /* Header: exact tag then three decimal integers. */
  {
    static const char tag[] = ROI_TAG;
    size_t len = sizeof(tag) - 1;
    size_t i2;
    for (i2 = 0; i2 < len; i2++) {
      c = fgetc(f);
      if (c != (unsigned char)tag[i2]) {
        fclose(f);
        return -1;
      }
    }
  }
  c = fgetc(f);
  if (!is_space(c)) {
    fclose(f);
    return -1;
  }
  c = skip_space(f);
  if (read_int(f, c, &w, &next) < 0) {
    fclose(f);
    return -1;
  }
  if (!is_space(next)) {
    fclose(f);
    return -1;
  }
  c = skip_space(f);
  if (read_int(f, c, &h, &next) < 0) {
    fclose(f);
    return -1;
  }
  if (!is_space(next)) {
    fclose(f);
    return -1;
  }
  c = skip_space(f);
  if (read_int(f, c, &nf, &next) < 0) {
    fclose(f);
    return -1;
  }
  if (next != EOF && !is_space(next)) {
    fclose(f);
    return -1;
  }

  if (w != width || h != height || nf != frames) {
    fclose(f);
    return -1;
  }

  roi = (thor_roi_t *)malloc(sizeof(*roi));
  if (roi == NULL) {
    fclose(f);
    return -1;
  }
  roi->width = width;
  roi->height = height;
  roi->frames = frames;
  roi->cells_x = (width + ROI_CELL_SIZE - 1) / ROI_CELL_SIZE;
  roi->cells_y = (height + ROI_CELL_SIZE - 1) / ROI_CELL_SIZE;

  total = (long)roi->frames * roi->cells_y * roi->cells_x;
  if (total <= 0 || total > (long)256 * 1024 * 1024) {
    free(roi);
    fclose(f);
    return -1;
  }
  roi->qp = (unsigned char *)malloc((size_t)total);
  if (roi->qp == NULL) {
    free(roi);
    fclose(f);
    return -1;
  }

  if (next != EOF)
    c = next;
  else
    c = fgetc(f);

  for (i = 0; i < total; i++) {
    long v;
    if (c == EOF || is_space(c))
      c = skip_space(f);
    if (c == EOF || read_int(f, c, &v, &next) < 0 || v > ROI_MAX_QP || v < 0) {
      free(roi->qp);
      free(roi);
      fclose(f);
      return -1;
    }
    roi->qp[i] = (unsigned char)v;
    c = next;
    /* The character after a value must be whitespace or end of file. */
    if (c != EOF && !is_space(c)) {
      free(roi->qp);
      free(roi);
      fclose(f);
      return -1;
    }
  }

  /* Only whitespace may follow the final value. */
  while ((c = fgetc(f)) != EOF) {
    if (!is_space(c)) {
      free(roi->qp);
      free(roi);
      fclose(f);
      return -1;
    }
  }

  fclose(f);
  *out = roi;
  return 0;
}

int thor_roi_qp(const thor_roi_t *roi, int frame, int cell_x, int cell_y)
{
  long index;
  if (roi == NULL)
    return -1;
  if (frame < 0 || frame >= roi->frames)
    return -1;
  if (cell_x < 0 || cell_x >= roi->cells_x)
    return -1;
  if (cell_y < 0 || cell_y >= roi->cells_y)
    return -1;
  index = ((long)frame * roi->cells_y + cell_y) * roi->cells_x + cell_x;
  return roi->qp[index];
}

int thor_roi_cells_x(const thor_roi_t *roi)
{
  return roi ? roi->cells_x : 0;
}

int thor_roi_cells_y(const thor_roi_t *roi)
{
  return roi ? roi->cells_y : 0;
}

int thor_roi_frames(const thor_roi_t *roi)
{
  return roi ? roi->frames : 0;
}

void thor_roi_free(thor_roi_t *roi)
{
  if (roi == NULL)
    return;
  free(roi->qp);
  free(roi);
}
