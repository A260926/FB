/*
 * ivtc_demo.c - offline IVTC command-line example.
 *
 * Usage: ivtc_demo <input.m2v> <output_prefix>
 *
 * Reads a complete 30000/1001 8-bit 4:2:0 interlaced MPEG-2 ES and runs
 * the production mpeg2_ivtc entry with the fixed demonstration options
 * {bob_cost=16384, repeat_weight=4, cadence_cost=4096}.
 *
 * Writes <output_prefix>.yuv (the selected output pictures, all three tight
 * planes concatenated per frame) and <output_prefix>.csv with one row per
 * delivered picture.  The CSV header is exactly:
 *   first_field,field_count,start27,end27,width,height
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpeg2ivtc.h"

struct demo_sink {
    FILE * yuv;
    FILE * csv;
    unsigned frames;
};

static int demo_emit (void * user, const mpeg2_ivtc_frame_t * f)
{
    struct demo_sink * s = (struct demo_sink *) user;
    unsigned p;
    for (p = 0; p < 3; ++p) {
        size_t count = (p == 0)
            ? (size_t) f->width * f->height
            : (size_t) f->width * f->height / 4;
        if (fwrite (f->planes[p], 1, count, s->yuv) != count)
            return -1;
    }
    if (fprintf (s->csv, "%llu,%u,%llu,%llu,%u,%u\n",
                 (unsigned long long) f->first_field,
                 f->field_count,
                 (unsigned long long) f->start27,
                 (unsigned long long) f->end27,
                 f->width, f->height) < 0)
        return -1;
    ++s->frames;
    return 0;
}

static uint8_t * read_file (const char * path, size_t * size_out)
{
    FILE * f = fopen (path, "rb");
    long n;
    uint8_t * buf;
    if (!f) {
        fprintf (stderr, "ivtc_demo: cannot open %s\n", path);
        return NULL;
    }
    if (fseek (f, 0, SEEK_END) != 0 || (n = ftell (f)) < 0) {
        fprintf (stderr, "ivtc_demo: cannot size %s\n", path);
        fclose (f);
        return NULL;
    }
    rewind (f);
    buf = (uint8_t *) malloc ((size_t) n ? (size_t) n : 1);
    if (!buf) {
        fclose (f);
        return NULL;
    }
    if ((size_t) fread (buf, 1, (size_t) n, f) != (size_t) n) {
        fprintf (stderr, "ivtc_demo: short read on %s\n", path);
        free (buf);
        fclose (f);
        return NULL;
    }
    fclose (f);
    *size_out = (size_t) n;
    return buf;
}

int main (int argc, char ** argv)
{
    const char * input, * prefix;
    char yuv_path[4096], csv_path[4096];
    uint8_t * data;
    size_t size;
    struct demo_sink sink;
    mpeg2_ivtc_options_t options = { 16384U, 4U, 4096U };
    int rc;

    if (argc != 3) {
        fprintf (stderr, "usage: %s <input.m2v> <output_prefix>\n", argv[0]);
        return 2;
    }
    input = argv[1];
    prefix = argv[2];

    if (snprintf (yuv_path, sizeof yuv_path, "%s.yuv", prefix)
        >= (int) sizeof yuv_path ||
        snprintf (csv_path, sizeof csv_path, "%s.csv", prefix)
        >= (int) sizeof csv_path) {
        fprintf (stderr, "ivtc_demo: output prefix too long\n");
        return 2;
    }

    data = read_file (input, &size);
    if (!data)
        return 2;

    memset (&sink, 0, sizeof sink);
    sink.yuv = fopen (yuv_path, "wb");
    sink.csv = fopen (csv_path, "w");
    if (!sink.yuv || !sink.csv) {
        fprintf (stderr, "ivtc_demo: cannot open outputs %s / %s\n",
                 yuv_path, csv_path);
        if (sink.yuv) fclose (sink.yuv);
        if (sink.csv) fclose (sink.csv);
        free (data);
        return 2;
    }
    if (fputs ("first_field,field_count,start27,end27,width,height\n",
               sink.csv) == EOF) {
        fclose (sink.yuv); fclose (sink.csv); free (data);
        return 2;
    }

    rc = mpeg2_ivtc (data, size, &options, demo_emit, &sink);

    if (fclose (sink.yuv) != 0 || fclose (sink.csv) != 0)
        rc = rc ? rc : -1;
    free (data);

    if (rc != 0) {
        fprintf (stderr, "ivtc_demo: mpeg2_ivtc failed with rc=%d for %s\n",
                 rc, input);
        return 1;
    }
    printf ("IVTC_DEMO_OK input=%s yuv=%s csv=%s frames=%u\n",
            input, yuv_path, csv_path, sink.frames);
    return 0;
}
