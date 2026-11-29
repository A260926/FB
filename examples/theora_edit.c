/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: example driver for the recompression-free Theora splice
           API (see ogg/theora_edit.h)

 usage: theora_edit INPUT OUTPUT [STREAM BEGIN END]...

 Builds a montage plan from the given zero-based, half-open frame
 intervals of the chained Theora streams in INPUT and writes the
 resulting single stream to OUTPUT.  Example:

   ./theora_edit in.ogv out.ogv 0 0 24 1 10 30

 takes frames [0,24) of stream 0 followed by frames [10,30) of
 stream 1.

 ********************************************************************/

#include <ogg/theora_edit.h>

#include <stdio.h>
#include <stdlib.h>

/* serial number for the produced stream */
#define OUTPUT_SERIAL 1

static int parse_u64(const char *s, uint64_t *v) {
  char *end = NULL;
  unsigned long long x;
  if (!s || !*s) return -1;
  x = strtoull(s, &end, 10);
  if (!end || *end) return -1;
  *v = (uint64_t)x;
  return 0;
}

int main(int argc, char **argv) {
  ogg_theora_cut *cuts = NULL;
  ogg_theora_plan *plan = NULL;
  FILE *in = NULL, *out = NULL;
  size_t count, i;
  int rc = 2;

  if (argc < 6 || (argc - 3) % 3 != 0) {
    fprintf(stderr, "usage: %s INPUT OUTPUT [STREAM BEGIN END]...\n",
            argv[0]);
    return 2;
  }
  count = (size_t)(argc - 3) / 3;
  cuts = malloc(count * sizeof(*cuts));
  if (!cuts) {
    fprintf(stderr, "out of memory\n");
    return 2;
  }
  for (i = 0; i < count; i++) {
    uint64_t stream, begin, end;
    if (parse_u64(argv[3 + 3 * i], &stream) ||
        parse_u64(argv[4 + 3 * i], &begin) ||
        parse_u64(argv[5 + 3 * i], &end) || stream > 0xffffffffu) {
      fprintf(stderr, "invalid cut: %s %s %s\n", argv[3 + 3 * i],
              argv[4 + 3 * i], argv[5 + 3 * i]);
      goto done;
    }
    cuts[i].stream = (uint32_t)stream;
    cuts[i].begin = begin;
    cuts[i].end = end;
  }

  in = fopen(argv[1], "rb");
  if (!in) {
    perror(argv[1]);
    goto done;
  }
  out = fopen(argv[2], "wb");
  if (!out) {
    perror(argv[2]);
    goto done;
  }
  if (ogg_theora_plan_create(in, cuts, count, &plan)) {
    fprintf(stderr, "could not build edit plan\n");
    goto done;
  }
  if (ogg_theora_plan_write(plan, out, OUTPUT_SERIAL)) {
    fprintf(stderr, "could not write output stream\n");
    goto done;
  }
  if (fflush(out)) {
    perror(argv[2]);
    goto done;
  }
  rc = 0;

done:
  ogg_theora_plan_destroy(plan);
  free(cuts);
  if (in) fclose(in);
  if (out && fclose(out)) {
    perror(argv[2]);
    rc = 1;
  }
  if (rc) remove(argv[2]);
  return rc;
}
