/*
 * field_ref.c - reference sampling of the existing full-frame output.
 */
#if HAVE_CONFIG_H
# include <config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#include "field_ref.h"
#include "libdv/bitstream.h"
#include "libdv/place.h"
#include "libdv/YV12.h"

uint8_t *
fr_load_frame(const char *path, size_t *size_out)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if(!f) { fprintf(stderr, "fr: cannot open %s\n", path); return NULL; }
    if(fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    sz = ftell(f);
    if(sz < 0) { fclose(f); return NULL; }
    rewind(f);
    buf = malloc((size_t)sz);
    if(!buf) { fclose(f); return NULL; }
    if(fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "fr: short read on %s\n", path);
        free(buf); fclose(f); return NULL;
    }
    fclose(f);
    if(size_out) *size_out = (size_t)sz;
    return buf;
}

uint8_t *
fr_decode_yuy2(dv_decoder_t *dec, const uint8_t *stream, int height)
{
    int width = dec->width;
    uint8_t *yuy2 = calloc((size_t)width * height * 2, 1);
    uint8_t *out[3] = { yuy2, NULL, NULL };
    int pitches[3] = { width * 2, 0, 0 };
    if(!yuy2) return NULL;
    dv_decode_full_frame(dec, stream, e_dv_color_yuv, out, pitches);
    return yuy2;
}

int
fr_decode_planar_420(dv_decoder_t *dec, const uint8_t *stream, fr_planar_t *out)
{
    bitstream_t bs = { 0 };
    dv_videosegment_t vs = { 0, 0, &bs };
    dv_videosegment_t *seg = &vs;
    uint16_t pitches16[3];
    uint8_t *pix[3];
    unsigned int dif = 0;
    int ds, v, m;
    int W = dec->width, H = dec->height;

    memset(out, 0, sizeof(*out));
    out->width = W; out->height = H;
    out->y = calloc((size_t)W * H, 1);
    out->u = calloc((size_t)(W / 2) * (H / 2), 1); /* Cb = b[5] */
    out->v = calloc((size_t)(W / 2) * (H / 2), 1); /* Cr = b[4] */
    if(!out->y || !out->u || !out->v) { fr_planar_free(out); return -1; }

    /* dv_mb420_YV12() writes pixels[1] = b[4] (Cr) and pixels[2] = b[5]
     * (Cb), i.e. standard YV12 plane order Y, V, U. */
    pix[0] = out->y; pix[1] = out->v; pix[2] = out->u;
    pitches16[0] = (uint16_t)W;
    pitches16[1] = pitches16[2] = (uint16_t)(W / 2);

    seg->isPAL = (dec->system == e_dv_system_625_50);
    for(ds = 0; ds < dec->num_dif_seqs; ds++) {
        dif += 6;
        for(v = 0; v < 27; v++) {
            if(!(v % 3)) dif++;
            _dv_bitstream_new_buffer(seg->bs,
                                     (uint8_t *)stream + dif * 80, 80 * 5);
            dv_parse_video_segment(seg, dec->quality);
            dif += 5;
            seg->i = ds;
            seg->k = v;
            dv_decode_video_segment(dec, seg, dec->quality);
            for(m = 0; m < 5; m++) {
                dv_macroblock_t *mb = &seg->mb[m];
                dv_place_macroblock(dec, seg, mb, m);
                dv_mb420_YV12(mb, pix, pitches16);
            }
        }
    }
    return 0;
}

void
fr_planar_free(fr_planar_t *p)
{
    if(!p) return;
    free(p->y); free(p->u); free(p->v);
    memset(p, 0, sizeof(*p));
}

void
fr_field_sizes(const dv_decoder_t *dec,
               int *yw, int *yh, int *cw, int *ch)
{
    dv_field_grid_dimensions(dec, DV_FIELD_EVEN_ROWS, yw, yh, cw, ch);
}

static size_t
compare_plane(const dv_field_plane_t *pl, int rows, int row_bytes,
              const uint8_t *(*ref_at)(void *ctx, int row, int col),
              void *ctx, int parity, int verbose,
              void (*report)(const char *))
{
    size_t mism = 0;
    int r, c;
    char msg[256];
    for(r = 0; r < rows; r++) {
        const uint8_t *got = pl->data + pl->offset + (size_t)r * pl->pitch;
        for(c = 0; c < row_bytes; c++) {
            const uint8_t *ref = ref_at(ctx, r, c);
            if(got[c] != *ref) {
                if(mism < 12 && verbose && report) {
                    snprintf(msg, sizeof(msg),
                             "    mismatch parity=%d row=%d col=%d got=%u ref=%u",
                             parity, r, c, (unsigned)got[c], (unsigned)*ref);
                    report(msg);
                }
                mism++;
            }
        }
    }
    return mism;
}

struct yuy2_ctx { const uint8_t *d; int W; int chroma; /* 0=Y,1=Cb,2=Cr */ int parity; };

static const uint8_t *
yuy2_ref_at(void *opaque, int field_row, int col)
{
    struct yuy2_ctx *c = opaque;
    int y = c->parity + field_row * 2; /* display frame row */
    if(c->chroma == 0)
        return &c->d[(size_t)y * c->W * 2 + 2 * col];
    /* chroma col col indexes the native 4:1:1 grid (W/4 samples); the
     * corresponding 4-luma span starts at luma x = 4*col. */
    return &c->d[(size_t)y * c->W * 2 + 8 * col + (c->chroma == 1 ? 1 : 3)];
}

struct planar_ctx { const uint8_t *d; int pitch; int parity; };

static const uint8_t *
planar_ref_at(void *opaque, int field_row, int col)
{
    struct planar_ctx *c = opaque;
    int y = c->parity + field_row * 2; /* row in the full-frame plane grid */
    return &c->d[(size_t)y * c->pitch + col];
}

size_t
fr_compare_field(const dv_decoder_t *dec, int parity,
                  const dv_field_view_t *view,
                  const uint8_t *yuy2, const fr_planar_t *planar,
                  void (*report)(const char *))
{
    int W = dec->width, H = dec->height;
    int yh = H / 2;
    size_t total = 0;

    if(!view) return 0;

    if(dec->sampling == e_dv_sample_420) {
        int cw = W / 2, ch = H / 4;
        struct planar_ctx cy = { planar->y, W, parity };
        struct planar_ctx cu = { planar->u, cw, parity };
        struct planar_ctx cv = { planar->v, cw, parity };
        total += compare_plane(&view->y, yh, W, planar_ref_at, &cy,
                              parity, 1, report);
        total += compare_plane(&view->u, ch, cw, planar_ref_at, &cu,
                              parity, 1, report);
        total += compare_plane(&view->v, ch, cw, planar_ref_at, &cv,
                              parity, 1, report);
    } else {
        int cw = W / 4, ch = H / 2;
        struct yuy2_ctx cy = { yuy2, W, 0, parity };
        struct yuy2_ctx cu = { yuy2, W, 1, parity };
        struct yuy2_ctx cv = { yuy2, W, 2, parity };
        total += compare_plane(&view->y, yh, W, yuy2_ref_at, &cy,
                              parity, 1, report);
        total += compare_plane(&view->u, ch, cw, yuy2_ref_at, &cu,
                              parity, 1, report);
        total += compare_plane(&view->v, ch, cw, yuy2_ref_at, &cv,
                              parity, 1, report);
    }
    return total;
}
