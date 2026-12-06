/*
 * field_example.c - end-to-end example for the dv_decode_fields() API.
 *
 * For each DV clip (default: the two shipped legal fixtures), this program:
 *   1. decodes the whole frame with the original dv_decode_full_frame()
 *      YUY2 entry point (the old API is untouched);
 *   2. decodes the same frame into TWO independent planar field views with
 *      per-plane pitch / offset / capacity (non-trivial layout, sentinel
 *      padding);
 *   3. prints every plane's size geometry, its four corner samples and the
 *      result of the unwritten-region (sentinel) check;
 *   4. verifies the field planes against the full-frame output sampled on
 *      the same independent parity grids;
 *   5. runs the SINGLE-field path (only field 0 requested) and repeats the
 *      corner / unwritten / reference checks;
 *   6. demonstrates the upfront view validation: an undersized chroma
 *      plane is rejected with -2 and nothing is written.
 *
 * Build/run via task_support/field_test.sh, or manually:
 *   cc -std=gnu99 -O2 -DHAVE_CONFIG_H=1 -I.task-build -I. -Ilibdv \
 *      task_support/field_example.c task_support/field_ref.c \
 *      .task-build/libdv.a -lm -pthread -o .task-build/field_example
 *   .task-build/field_example [ntsc.dv pal.dv ...]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include "libdv/dv.h"
#include "field_ref.h"

#define SENTINEL 0xA5

static void
print_corners(const char *name, const dv_field_plane_t *pl, int rows, int cols)
{
    uint8_t tl = pl->data[pl->offset + 0 * pl->pitch + 0];
    uint8_t tr = pl->data[pl->offset + 0 * pl->pitch + (cols - 1)];
    uint8_t bl = pl->data[pl->offset + (size_t)(rows - 1) * pl->pitch + 0];
    uint8_t br = pl->data[pl->offset + (size_t)(rows - 1) * pl->pitch + (cols - 1)];
    printf("    plane %s: grid=%3dx%-3d pitch=%4d off=%3zu cap=%6zu "
           "corners TL=%3u TR=%3u BL=%3u BR=%3u\n",
           name, cols, rows, pl->pitch, pl->offset, pl->capacity,
           tl, tr, bl, br);
}

/* Count sentinel bytes in regions the decoder must never write. */
static int
unwritten_check(const char *tag, const uint8_t *block, size_t block_size,
                const dv_field_plane_t *pl, int row_bytes, int rows)
{
    size_t bad = 0, checked = 0, i;
    int r, c;

    for(i = 0; i < pl->offset && i < block_size; i++) {
        checked++; if(block[i] != SENTINEL) bad++;
    }
    for(r = 0; r < rows; r++) {
        size_t row_start = pl->offset + (size_t)r * pl->pitch;
        for(c = row_bytes; c < pl->pitch; c++) {
            size_t idx = row_start + (size_t)c;
            checked++;
            if(idx < block_size && block[idx] != SENTINEL) bad++;
        }
    }
    {
        size_t end = pl->offset + (size_t)(rows - 1) * pl->pitch
                     + (size_t)row_bytes;
        for(i = end; i < block_size; i++) {
            checked++; if(block[i] != SENTINEL) bad++;
        }
    }
    printf("    unwritten[%s]: checked %6zu padding/slack/prefix bytes, "
           "touched=%zu -> %s\n",
           tag, checked, bad, bad == 0 ? "OK" : "FAIL");
    return bad == 0;
}

/* One independently laid-out plane storage block. */
typedef struct {
    uint8_t *block;
    dv_field_plane_t pl;
    int row_bytes, rows;
} ex_plane_t;

static ex_plane_t *
ex_plane_new(int row_bytes, int rows, int pad, size_t offset)
{
    ex_plane_t *e = calloc(1, sizeof(*e));
    size_t size = offset + (size_t)(rows - 1) * (size_t)(row_bytes + pad)
                  + (size_t)row_bytes + 64; /* tail slack */
    e->block = malloc(size);
    memset(e->block, SENTINEL, size);
    e->row_bytes = row_bytes;
    e->rows = rows;
    e->pl.data = e->block;
    e->pl.offset = offset;
    e->pl.capacity = size;
    e->pl.pitch = row_bytes + pad;
    return e;
}

static void
ex_plane_free(ex_plane_t *e)
{
    if(!e) return;
    free(e->block);
    free(e);
}

static int
run_clip(const char *path)
{
    size_t stream_size = 0;
    uint8_t *stream = fr_load_frame(path, &stream_size);
    dv_decoder_t *dec;
    uint8_t *yuy2;
    fr_planar_t planar;
    int yw, yh, cw, ch;
    ex_plane_t *ey[2] = {0}, *eu[2] = {0}, *ev[2] = {0};
    dv_field_view_t fields[2];
    ex_plane_t *only_y, *only_u, *only_v;
    dv_field_view_t only0;
    int rc, ok = 1;
    size_t mism;

    printf("\n============================================================\n");
    printf("CLIP %s (%zu bytes)\n", path, stream_size);
    if(!stream) return 1;

    dec = dv_decoder_new(0, 0, 0);
    if(dv_parse_header(dec, stream) < 0) {
        printf("  dv_parse_header failed\n"); return 1;
    }
    dv_set_quality(dec, DV_QUALITY_BEST);
    dv_field_grid_dimensions(dec, DV_FIELD_EVEN_ROWS, &yw, &yh, &cw, &ch);
    printf("  format: %s sampling=%s %dx%d  -> field Y %dx%d, U/V %dx%d\n",
           dec->system == e_dv_system_625_50 ? "PAL 625/50" : "NTSC 525/60",
           dec->sampling == e_dv_sample_420 ? "4:2:0" : "4:1:1",
           dec->width, dec->height, yw, yh, cw, ch);

    /* ---- 1. original full-frame API (packed YUY2) ---- */
    yuy2 = fr_decode_yuy2(dec, stream, dec->height);
    printf("  full-frame dv_decode_full_frame(YUY2): %d x %d, "
           "buffer=%zu bytes; sample row144 x80 Y=%u Cb=%u Cr=%u\n",
           dec->width, dec->height, (size_t)dec->width * dec->height * 2,
           yuy2[(size_t)144 * dec->width * 2 + 160],
           yuy2[(size_t)144 * dec->width * 2 + 161],
           yuy2[(size_t)144 * dec->width * 2 + 163]);

    if(dec->sampling == e_dv_sample_420)
        fr_decode_planar_420(dec, stream, &planar);
    else
        memset(&planar, 0, sizeof(planar));

    /* ---- 2. two field views, each plane with its own layout ---- */
    for(int p = 0; p < 2; p++) {
        ey[p] = ex_plane_new(yw, yh, 16 + p * 4, 8 + p * 16);
        eu[p] = ex_plane_new(cw, ch, 8 + p * 2, 4 + p * 8);
        ev[p] = ex_plane_new(cw, ch, 8 + p * 2, 4 + p * 8);
        fields[p].y = ey[p]->pl;
        fields[p].u = eu[p]->pl;
        fields[p].v = ev[p]->pl;
    }

    rc = dv_decode_fields(dec, stream, &fields[DV_FIELD_EVEN_ROWS],
                          &fields[DV_FIELD_ODD_ROWS]);
    printf("  dv_decode_fields(two views) returned %d\n", rc);
    if(rc != 0) { printf("  ERROR: decode failed\n"); return 1; }

    for(int p = 0; p < 2; p++) {
        const char *tag = p == DV_FIELD_EVEN_ROWS ? "field0 EVEN display rows"
                                                  : "field1 ODD  display rows";
        printf("  -- %s --\n", tag);
        print_corners("Y", &fields[p].y, yh, yw);
        print_corners("U", &fields[p].u, ch, cw);
        print_corners("V", &fields[p].v, ch, cw);
        ok &= unwritten_check("Y", ey[p]->block, ey[p]->pl.capacity,
                              &fields[p].y, yw, yh);
        ok &= unwritten_check("U", eu[p]->block, eu[p]->pl.capacity,
                              &fields[p].u, cw, ch);
        ok &= unwritten_check("V", ev[p]->block, ev[p]->pl.capacity,
                              &fields[p].v, cw, ch);
        mism = fr_compare_field(dec, p, &fields[p], yuy2,
                                dec->sampling == e_dv_sample_420 ? &planar : NULL,
                                NULL);
        printf("    reference-grid comparison: %zu differing bytes -> %s\n",
               mism, mism == 0 ? "EXACT MATCH" : "MISMATCH");
        if(mism != 0) ok = 0;
    }

    /* ---- 3. single-field delivery (only even field) ---- */
    only_y = ex_plane_new(yw, yh, 0, 0); /* tight canonical pitch */
    only_u = ex_plane_new(cw, ch, 0, 0);
    only_v = ex_plane_new(cw, ch, 0, 0);
    only0.y = only_y->pl; only0.u = only_u->pl; only0.v = only_v->pl;
    rc = dv_decode_fields(dec, stream, &only0, NULL);
    printf("  dv_decode_fields(even only, odd=NULL) returned %d\n", rc);
    if(rc == 0) {
        print_corners("Y", &only0.y, yh, yw);
        print_corners("U", &only0.u, ch, cw);
        print_corners("V", &only0.v, ch, cw);
        ok &= unwritten_check("only-Y", only_y->block, only_y->pl.capacity,
                              &only0.y, yw, yh);
        mism = fr_compare_field(dec, DV_FIELD_EVEN_ROWS, &only0, yuy2,
                                dec->sampling == e_dv_sample_420 ? &planar : NULL,
                                NULL);
        printf("    single-field reference comparison: %zu differing bytes -> %s\n",
               mism, mism == 0 ? "EXACT MATCH" : "MISMATCH");
        if(mism != 0) ok = 0;
    } else ok = 0;

    /* ---- 4. upfront validation: too-small U plane must be rejected ---- */
    {
        ex_plane_t *bad = ex_plane_new(cw, ch, 0, 0);
        free(bad->block);
        bad->block = malloc(32);
        memset(bad->block, SENTINEL, 32);
        bad->pl.data = bad->block;
        bad->pl.capacity = 32;
        bad->pl.pitch = cw;
        fields[DV_FIELD_ODD_ROWS].u = bad->pl; /* corrupt only the odd U view */
        rc = dv_decode_fields(dec, stream, &fields[DV_FIELD_EVEN_ROWS],
                              &fields[DV_FIELD_ODD_ROWS]);
        {
            int intact = 1;
            for(int b = 0; b < 32; b++)
                if(bad->block[b] != SENTINEL) intact = 0;
            printf("  validation: undersized odd U plane -> dv_decode_fields=%d "
                   "(expected -2); sentinel intact=%s\n",
                   rc, intact ? "yes" : "NO");
            if(rc != -2 || !intact) ok = 0;
        }
        ex_plane_free(bad);
        /* restore the good descriptor (free already released the wrapper;
         * fields[1].u now dangles but is not used afterwards). */
    }

    if(dec->sampling == e_dv_sample_420) fr_planar_free(&planar);
    free(yuy2);
    for(int p = 0; p < 2; p++) {
        ex_plane_free(ey[p]); ex_plane_free(eu[p]); ex_plane_free(ev[p]);
    }
    ex_plane_free(only_y); ex_plane_free(only_u); ex_plane_free(only_v);
    dv_decoder_free(dec);
    free(stream);
    printf("  CLIP RESULT: %s\n", ok ? "OK" : "FAILED");
    return ok ? 0 : 1;
}

int
main(int argc, char **argv)
{
    static const char *default_clips[] = {
        "task_support/fixtures/ntsc.dv",
        "task_support/fixtures/pal.dv",
    };
    int rc = 0;
    if(argc > 1) {
        for(int i = 1; i < argc; i++)
            if(run_clip(argv[i]) != 0) rc = 1;
    } else {
        for(unsigned i = 0; i < sizeof(default_clips)/sizeof(default_clips[0]); i++)
            if(run_clip(default_clips[i]) != 0) rc = 1;
    }
    printf("\n%s\n", rc == 0 ? "FIELD_EXAMPLE_OK" : "FIELD_EXAMPLE_FAILED");
    return rc;
}
