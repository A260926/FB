/*
 * field_test.c - tests for dv_decode_fields().
 *
 * Coverage:
 *  - attached legal NTSC 4:1:1 and PAL 4:2:0 clips;
 *  - generated row-parity colour clips (task_support/fixtures/parity_*.dv);
 *  - byte-exact agreement with the existing full-frame output sampled on
 *    the independent parity grids (YUY2 oracle for NTSC Y/U/V and all Y;
 *    shipped dv_mb420_YV12 planar oracle for PAL U/V);
 *  - independent per-plane pitch / offset / capacity layouts and
 *    untouched padding / slack regions;
 *  - single-field delivery (both parities separately) with the whole
 *    segment parse still producing a complete grid;
 *  - upfront validation / atomic failure (undersized chroma, tight pitch,
 *    missing plane, no views, unparsed decoder) with no output mutation;
 *  - parity colour semantics of the generated clips;
 *  - regression of the original RGB full-frame behaviour on the fixtures.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include "libdv/dv.h"
#include "field_ref.h"

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if(!(cond)) { g_failures++; printf("  CHECK FAILED: "); printf(__VA_ARGS__); printf("\n"); } \
} while(0)

static void
print_line(const char *msg)
{
    printf("%s\n", msg);
}

/* Allocate one plane storage block filled with sentinel and build a
 * descriptor with a random-ish but deterministic offset/pitch/slack. */
typedef struct {
    uint8_t *block;
    size_t   block_size;
    dv_field_plane_t pl;
} test_plane_t;

static test_plane_t *
make_plane(int row_bytes, int rows, int pitch_pad, size_t offset,
           size_t extra_tail, uint8_t sentinel)
{
    test_plane_t *tp = calloc(1, sizeof(*tp));
    size_t need = offset + (size_t)(rows - 1) * (size_t)(row_bytes + pitch_pad)
                  + (size_t)row_bytes + extra_tail;
    /* pitch is row_bytes + pitch_pad */
    tp->block_size = need;
    tp->block = malloc(need);
    memset(tp->block, sentinel, need);
    tp->pl.data = tp->block;
    tp->pl.offset = offset;
    tp->pl.capacity = need;
    tp->pl.pitch = row_bytes + pitch_pad;
    return tp;
}

static void
free_plane(test_plane_t *tp)
{
    if(!tp) return;
    free(tp->block);
    free(tp);
}

static uint8_t
plane_sample(const dv_field_plane_t *pl, int row, int col)
{
    return pl->data[pl->offset + (size_t)row * (size_t)pl->pitch + col];
}

/* Verify every byte that the decoder must not touch stays at sentinel. */
static void
check_unwritten(const char *tag, const test_plane_t *tp, int row_bytes,
                int rows, uint8_t sentinel)
{
    const dv_field_plane_t *pl = &tp->pl;
    size_t i;
    int r;
    size_t bad_prefix = 0, bad_pad = 0, bad_tail = 0;

    for(i = 0; i < pl->offset && i < tp->block_size; i++)
        if(tp->block[i] != sentinel) bad_prefix++;

    for(r = 0; r < rows; r++) {
        size_t row_start = pl->offset + (size_t)r * pl->pitch;
        int c;
        for(c = row_bytes; c < pl->pitch; c++) {
            size_t idx = row_start + (size_t)c;
            if(idx < tp->block_size && tp->block[idx] != sentinel) bad_pad++;
        }
    }
    {
        size_t written_end = pl->offset
            + (size_t)(rows - 1) * (size_t)pl->pitch + (size_t)row_bytes;
        for(i = written_end; i < tp->block_size; i++)
            if(tp->block[i] != sentinel) bad_tail++;
    }
    CHECK(bad_prefix == 0, "%s: prefix/offset region touched (%zu bytes)", tag, bad_prefix);
    CHECK(bad_pad == 0, "%s: inter-row padding touched (%zu bytes)", tag, bad_pad);
    CHECK(bad_tail == 0, "%s: tail slack touched (%zu bytes)", tag, bad_tail);
}

/* Build a two-field view set with padded pitches and offsets. */
typedef struct {
    test_plane_t *py[2], *pu[2], *pv[2];
    dv_field_view_t view[2];
} layout_t;

static layout_t *
make_layout(const dv_decoder_t *dec, int padded, uint8_t sentinel)
{
    int yw, yh, cw, ch;
    layout_t *L = calloc(1, sizeof(*L));
    fr_field_sizes(dec, &yw, &yh, &cw, &ch);
    for(int p = 0; p < 2; p++) {
        if(padded) {
            L->py[p] = make_plane(yw, yh, 17, (size_t)(7 + p * 3), 31, sentinel);
            L->pu[p] = make_plane(cw, ch,  9, (size_t)(5 + p * 2), 17, sentinel);
            L->pv[p] = make_plane(cw, ch,  9, (size_t)(5 + p * 2), 17, sentinel);
        } else {
            L->py[p] = make_plane(yw, yh, 0, 0, 0, sentinel);
            L->pu[p] = make_plane(cw, ch, 0, 0, 0, sentinel);
            L->pv[p] = make_plane(cw, ch, 0, 0, 0, sentinel);
        }
        L->view[p].y = L->py[p]->pl;
        L->view[p].u = L->pu[p]->pl;
        L->view[p].v = L->pv[p]->pl;
    }
    return L;
}

static void
free_layout(layout_t *L)
{
    if(!L) return;
    for(int p = 0; p < 2; p++) {
        free_plane(L->py[p]); free_plane(L->pu[p]); free_plane(L->pv[p]);
    }
    free(L);
}

static double
plane_mean(const dv_field_plane_t *pl, int rows, int cols)
{
    uint64_t sum = 0;
    int r, c;
    for(r = 0; r < rows; r++)
        for(c = 0; c < cols; c++)
            sum += plane_sample(pl, r, c);
    return (double)sum / ((double)rows * cols);
}

/* Cross-check a field Y plane against the Y bytes of a packed YUY2
 * full-frame decode (the original e_dv_color_yuv entry point).  The Y
 * byte of display pixel (y,x) is always at rowbase + 2*x. */
static size_t
compare_yuy2_y(const dv_decoder_t *dec, int parity,
               const dv_field_view_t *view, const uint8_t *yuy2)
{
    int W = dec->width, yh = dec->height / 2;
    size_t mism = 0;
    int fr, x;
    for(fr = 0; fr < yh; fr++) {
        int y = parity + 2 * fr;
        const uint8_t *row = yuy2 + (size_t)y * W * 2;
        for(x = 0; x < W; x++) {
            uint8_t got = plane_sample(&view->y, fr, x);
            if(got != row[2 * x]) mism++;
        }
    }
    return mism;
}

static void
run_clip(const char *path, int expect_pal, int expect_sampling,
         int parity_clip)
{
    size_t stream_size = 0;
    uint8_t *stream = fr_load_frame(path, &stream_size);
    dv_decoder_t *dec;
    uint8_t *yuy2;
    fr_planar_t planar;
    layout_t *Lpad, *Ltight;
    int yw, yh, cw, ch;
    int rc;

    printf("CLIP %s (size=%zu)\n", path, stream_size);
    CHECK(stream != NULL, "load %s", path);
    if(!stream) return;

    dec = dv_decoder_new(0, 0, 0);
    CHECK(dec != NULL, "decoder new");
    CHECK(dv_parse_header(dec, stream) >= 0, "parse header %s", path);
    CHECK(dec->width == 720, "width 720");
    CHECK(dec->height == (expect_pal ? 576 : 480), "height %d", dec->height);
    CHECK((int)dec->sampling == expect_sampling, "sampling %d", dec->sampling);
    dv_set_quality(dec, DV_QUALITY_BEST);
    fr_field_sizes(dec, &yw, &yh, &cw, &ch);
    printf("  grids: field Y %dx%d  U/V %dx%d (sampling=%d)\n",
           yw, yh, cw, ch, dec->sampling);

    yuy2 = fr_decode_yuy2(dec, stream, dec->height);
    CHECK(yuy2 != NULL, "yuy2 reference");
    if(expect_pal) {
        CHECK(fr_decode_planar_420(dec, stream, &planar) == 0, "planar 420 ref");
    } else {
        memset(&planar, 0, sizeof(planar));
    }

    /* --- both fields, padded independent layouts --- */
    Lpad = make_layout(dec, 1, 0xA5);
    rc = dv_decode_fields(dec, stream, &Lpad->view[0], &Lpad->view[1]);
    CHECK(rc == 0, "dv_decode_fields both padded rc=%d", rc);
    if(rc == 0) {
        size_t m0 = fr_compare_field(dec, 0, &Lpad->view[0], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        size_t m1 = fr_compare_field(dec, 1, &Lpad->view[1], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        CHECK(m0 == 0, "padded even field matches full-frame grid (%zu mismatches)", m0);
        CHECK(m1 == 0, "padded odd  field matches full-frame grid (%zu mismatches)", m1);
        {
            size_t y0 = compare_yuy2_y(dec, 0, &Lpad->view[0], yuy2);
            size_t y1 = compare_yuy2_y(dec, 1, &Lpad->view[1], yuy2);
            CHECK(y0 == 0, "even field Y also matches YUY2 full-frame Y (%zu)", y0);
            CHECK(y1 == 0, "odd  field Y also matches YUY2 full-frame Y (%zu)", y1);
        }
        check_unwritten("even.Y", Lpad->py[0], yw, yh, 0xA5);
        check_unwritten("even.U", Lpad->pu[0], cw, ch, 0xA5);
        check_unwritten("even.V", Lpad->pv[0], cw, ch, 0xA5);
        check_unwritten("odd.Y",  Lpad->py[1], yw, yh, 0xA5);
        check_unwritten("odd.U",  Lpad->pu[1], cw, ch, 0xA5);
        check_unwritten("odd.V",  Lpad->pv[1], cw, ch, 0xA5);
    }

    /* --- both fields, tight canonical layouts --- */
    Ltight = make_layout(dec, 0, 0x00);
    rc = dv_decode_fields(dec, stream, &Ltight->view[0], &Ltight->view[1]);
    CHECK(rc == 0, "tight both rc=%d", rc);
    if(rc == 0) {
        size_t m0 = fr_compare_field(dec, 0, &Ltight->view[0], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        size_t m1 = fr_compare_field(dec, 1, &Ltight->view[1], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        CHECK(m0 == 0, "tight even field exact (%zu)", m0);
        CHECK(m1 == 0, "tight odd field exact (%zu)", m1);
    }

    /* --- single-field delivery, each parity on its own fresh buffers --- */
    {
        layout_t *Lonly0 = make_layout(dec, 1, 0x5A);
        layout_t *Lonly1 = make_layout(dec, 1, 0x5A);
        rc = dv_decode_fields(dec, stream, &Lonly0->view[0], NULL);
        CHECK(rc == 0, "even-only rc=%d", rc);
        if(rc == 0) {
            size_t m = fr_compare_field(dec, 0, &Lonly0->view[0], yuy2,
                                        expect_pal ? &planar : NULL, print_line);
            CHECK(m == 0, "even-only complete grid exact (%zu)", m);
            check_unwritten("even-only.Y", Lonly0->py[0], yw, yh, 0x5A);
        }
        rc = dv_decode_fields(dec, stream, NULL, &Lonly1->view[1]);
        CHECK(rc == 0, "odd-only rc=%d", rc);
        if(rc == 0) {
            size_t m = fr_compare_field(dec, 1, &Lonly1->view[1], yuy2,
                                        expect_pal ? &planar : NULL, print_line);
            CHECK(m == 0, "odd-only complete grid exact (%zu)", m);
            check_unwritten("odd-only.Y", Lonly1->py[1], yw, yh, 0x5A);
        }
        /* single-field output must equal the corresponding plane of the
         * two-field run (same decode path, deterministic). */
        if(rc == 0 && Lpad) {
            int r, c, diffs = 0;
            for(r = 0; r < yh; r++)
                for(c = 0; c < yw; c++)
                    if(plane_sample(&Lonly1->view[1].y, r, c)
                       != plane_sample(&Lpad->view[1].y, r, c))
                        diffs++;
            CHECK(diffs == 0, "odd-only Y equals two-field odd Y (%d diffs)", diffs);
        }
        free_layout(Lonly0);
        free_layout(Lonly1);
    }

    /* --- parity colour semantics for the generated clips --- */
    if(parity_clip && rc == 0 && Lpad) {
        double y0mean = plane_mean(&Lpad->view[0].y, yh, yw);
        double y1mean = plane_mean(&Lpad->view[1].y, yh, yw);
        uint8_t e_c0 = plane_sample(&Lpad->view[0].y, 0, 0); /* display row 0, x0: yellow */
        uint8_t o_c0 = plane_sample(&Lpad->view[1].y, 0, 0); /* display row 1, x0: navy   */
        printf("  parity clip means: even-Y=%.1f odd-Y=%.1f gap=%.1f; "
               "corner Y even=%u odd=%u\n",
               y0mean, y1mean, y0mean - y1mean, e_c0, o_c0);
        CHECK(y0mean - y1mean > 60.0, "even/odd field luma means differ >60 (got %.1f)",
              y0mean - y1mean);
        CHECK(e_c0 > 170, "even top-left corner bright yellow (Y=%u)", e_c0);
        CHECK(o_c0 < 100, "odd top-left corner dark navy (Y=%u)", o_c0);

        if(!expect_pal) {
            /* 4:1:1 chroma is full vertical rate: field chroma corners
             * keep the row-parity palette (yellow vs navy at x zone 0).
             * Bounds are directional and tolerant of DV lossy coding and
             * the encoder's YUV matrix. */
            uint8_t eu = plane_sample(&Lpad->view[0].u, 0, 0);
            uint8_t ev = plane_sample(&Lpad->view[0].v, 0, 0);
            uint8_t ou = plane_sample(&Lpad->view[1].u, 0, 0);
            uint8_t ov = plane_sample(&Lpad->view[1].v, 0, 0);
            printf("  NTSC parity chroma corner: even U=%u V=%u ; odd U=%u V=%u\n",
                   eu, ev, ou, ov);
            CHECK(eu < 80 && ev > 135, "even yellow corner: low U, above-neutral V (U=%u V=%u)", eu, ev);
            CHECK(ou > 160 && ov < 135, "odd navy corner: high U, below-neutral V (U=%u V=%u)", ou, ov);
        }

        /* The full-frame YUY2 itself must show strong row-parity contrast,
         * proving the fixture really carries parity-distinct rows. */
        {
            int FW = dec->width;
            double me = 0, mo = 0; int n;
            for(int y = 0; y < dec->height; y++) {
                uint64_t s = 0;
                for(int x = 0; x < FW; x += 2)
                    s += yuy2[(size_t)y * FW * 2 + 2 * x]
                       + yuy2[(size_t)y * FW * 2 + 2 * x + 2];
                if(y & 1) mo += (double)s / FW; else me += (double)s / FW;
            }
            n = dec->height / 2;
            me /= n; mo /= n;
            printf("  full-frame row parity Y means: even=%.1f odd=%.1f gap=%.1f\n",
                   me, mo, me - mo);
            CHECK(me - mo > 60.0, "fixture row-parity luma contrast >60 (%.1f)", me - mo);
        }
    }

    if(expect_pal) fr_planar_free(&planar);
    free(yuy2);
    free_layout(Lpad);
    free_layout(Ltight);
    dv_decoder_free(dec);
    free(stream);
}

/* Validation / atomicity cases run against the attached NTSC fixture. */
static void
run_validation(void)
{
    size_t sz = 0;
    uint8_t *stream = fr_load_frame("task_support/fixtures/ntsc.dv", &sz);
    dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
    layout_t *L;
    int rc;
    size_t i;

    printf("VALIDATION / atomicity\n");
    CHECK(stream && dv_parse_header(dec, stream) >= 0, "setup for validation");
    dv_set_quality(dec, DV_QUALITY_BEST);
    L = make_layout(dec, 1, 0xCC);

    /* 1. both views NULL */
    rc = dv_decode_fields(dec, stream, NULL, NULL);
    CHECK(rc == -1, "NULL both views -> -1 (got %d)", rc);

    /* 2. decoder without parsed header */
    {
        dv_decoder_t *raw = dv_decoder_new(0, 0, 0);
        rc = dv_decode_fields(raw, stream, &L->view[0], &L->view[1]);
        CHECK(rc == -1, "unparsed decoder -> -1 (got %d)", rc);
        dv_decoder_free(raw);
    }

    /* 3. NULL buffer */
    rc = dv_decode_fields(dec, NULL, &L->view[0], &L->view[1]);
    CHECK(rc == -1, "NULL buffer -> -1 (got %d)", rc);

    /* 4. undersized chroma plane in the odd view: must fail -2 and leave
     * every storage byte untouched (all blocks are sentinel 0xCC). */
    {
        test_plane_t *badU = make_plane(180, 240, 0, 0, 0, 0xCC);
        /* shrink capacity far below the required 240*pitch bytes */
        free(badU->block);
        badU->block = malloc(64);
        memset(badU->block, 0xCC, 64);
        badU->pl.data = badU->block;
        badU->pl.capacity = 64;
        badU->pl.pitch = 180;

        /* snapshot every valid plane block byte first (all sentinel) */
        rc = dv_decode_fields(dec, stream, &L->view[0], NULL);
        CHECK(rc == 0, "precondition even-only decode ok (rc=%d)", rc);
        /* refill even buffers with sentinel again so the atomicity check is
         * meaningful for the failed call. */
        for(int p = 0; p < 2; p++) {
            memset(L->py[p]->block, 0xCC, L->py[p]->block_size);
            memset(L->pu[p]->block, 0xCC, L->pu[p]->block_size);
            memset(L->pv[p]->block, 0xCC, L->pv[p]->block_size);
        }

        dv_field_view_t odd = L->view[1];
        odd.u = badU->pl;
        rc = dv_decode_fields(dec, stream, &L->view[0], &odd);
        CHECK(rc == -2, "undersized U -> -2 (got %d)", rc);

        {
            size_t touched = 0;
            for(int p = 0; p < 2; p++) {
                test_plane_t *tps[3] = { L->py[p], L->pu[p], L->pv[p] };
                for(int q = 0; q < 3; q++)
                    for(i = 0; i < tps[q]->block_size; i++)
                        if(tps[q]->block[i] != 0xCC) touched++;
            }
            for(i = 0; i < 64; i++)
                if(badU->block[i] != 0xCC) touched++;
            CHECK(touched == 0, "failed call wrote no output bytes (%zu touched)", touched);
        }
        free_plane(badU);
    }

    /* 5. pitch smaller than the row width -> -2 */
    {
        layout_t *B = make_layout(dec, 0, 0x11);
        B->view[0].y.pitch = 16; /* Y row needs 720 */
        rc = dv_decode_fields(dec, stream, &B->view[0], NULL);
        CHECK(rc == -2, "tight pitch -> -2 (got %d)", rc);
        free_layout(B);
    }

    /* 6. NULL plane data -> -2 */
    {
        layout_t *B = make_layout(dec, 0, 0x11);
        B->view[0].v.data = NULL;
        rc = dv_decode_fields(dec, stream, &B->view[0], NULL);
        CHECK(rc == -2, "NULL plane data -> -2 (got %d)", rc);
        free_layout(B);
    }

    free_layout(L);
    dv_decoder_free(dec);
    free(stream);
}

/* Regression: the original RGB full-frame API and its fixture assertions
 * from task_support/raster.c keep working. */
static void
run_rgb_regression(void)
{
    static const char *fixtures[2] = {
        "task_support/fixtures/ntsc.dv",
        "task_support/fixtures/pal.dv",
    };
    for(int pal = 0; pal < 2; pal++) {
        int width = 720, height = pal ? 576 : 480;
        size_t total = (size_t)width * height * 3;
        size_t stream_size = pal ? 144000u : 120000u;
        uint8_t *decoded = calloc(total, 1);
        uint8_t *stream = malloc(stream_size);
        FILE *file = fopen(fixtures[pal], "rb");
        dv_decoder_t *dec;
        uint8_t *out[1];
        int pitch;
        uint64_t sum = 0;
        size_t left, right;
        int i;
        CHECK(decoded && stream && file, "rgb regression setup %d", pal);
        if(!file) continue;
        CHECK(fread(stream, 1, stream_size, file) == stream_size, "read fixture");
        CHECK(fgetc(file) == EOF, "fixture is exactly one frame");
        fclose(file);

        dec = dv_decoder_new(0, 0, 0);
        CHECK(dv_parse_header(dec, stream) >= 0, "rgb parse");
        CHECK(dec->width == width && dec->height == height, "rgb dims");
        dv_set_quality(dec, DV_QUALITY_BEST);
        out[0] = decoded;
        pitch = width * 3;
        dv_decode_full_frame(dec, stream, e_dv_color_rgb, out, &pitch);
        for(i = 0; i < (int)total; i++) sum += decoded[i];
        CHECK(sum && sum < total * 255, "rgb non-trivial sum %" PRIu64, sum);
        left  = 3 * ((size_t)144 * width + 80);
        right = 3 * ((size_t)144 * width + 640);
        CHECK(decoded[left] > decoded[right] && decoded[left + 2] < decoded[right + 2],
              "rgb baseline stripe colours preserved (%u,%u,%u) vs (%u,%u,%u)",
              decoded[left], decoded[left+1], decoded[left+2],
              decoded[right], decoded[right+1], decoded[right+2]);
        dv_decoder_free(dec);
        free(stream);
        free(decoded);
    }
}

/* Capture-card style layout: all six planes (2 fields x Y/U/V) live in
 * ONE shared storage block at distinct offsets with independent padded
 * pitches and 64-byte sentinel guard gaps between regions. */
static void
run_shared_buffer(const char *path, int expect_pal)
{
    size_t stream_size = 0;
    uint8_t *stream = fr_load_frame(path, &stream_size);
    dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
    uint8_t *yuy2;
    fr_planar_t planar;
    int yw, yh, cw, ch;
    /* plane descriptor order: [parity][plane 0=Y,1=U,2=V] */
    dv_field_plane_t planes[2][3];
    dv_field_view_t views[2];
    int row_bytes[3], rows[3], pads[3];
    size_t offsets[2][3];
    size_t total = 0;
    uint8_t *block;
    int p, q, r;
    int rc;

    printf("SHARED-BUFFER %s\n", path);
    memset(planes, 0, sizeof(planes));
    memset(views, 0, sizeof(views));
    CHECK(stream && dec && dv_parse_header(dec, stream) >= 0, "shared setup");
    dv_set_quality(dec, DV_QUALITY_BEST);
    fr_field_sizes(dec, &yw, &yh, &cw, &ch);
    yuy2 = fr_decode_yuy2(dec, stream, dec->height);
    if(expect_pal) fr_decode_planar_420(dec, stream, &planar);
    else memset(&planar, 0, sizeof(planar));

    row_bytes[0] = yw; rows[0] = yh; pads[0] = 32;
    row_bytes[1] = cw; rows[1] = ch; pads[1] = 12;
    row_bytes[2] = cw; rows[2] = ch; pads[2] = 12;

    /* Lay the six regions out back-to-back with guard gaps. */
    for(p = 0; p < 2; p++)
        for(q = 0; q < 3; q++) {
            int pitch = row_bytes[q] + pads[q];
            size_t span = (size_t)(rows[q] - 1) * (size_t)pitch
                          + (size_t)row_bytes[q];
            offsets[p][q] = total + 64; /* 64-byte guard before region */
            total = offsets[p][q] + span + 64; /* guard after */
        }
    block = malloc(total);
    CHECK(block != NULL, "shared block alloc %zu", total);
    memset(block, 0x7E, total);

    for(p = 0; p < 2; p++)
        for(q = 0; q < 3; q++) {
            planes[p][q].data = block;
            planes[p][q].offset = offsets[p][q];
            planes[p][q].capacity = total; /* whole shared block */
            planes[p][q].pitch = row_bytes[q] + pads[q];
        }
    /* Copy the fully populated descriptors into the view structs. */
    for(p = 0; p < 2; p++) {
        views[p].y = planes[p][0];
        views[p].u = planes[p][1];
        views[p].v = planes[p][2];
    }

    rc = dv_decode_fields(dec, stream, &views[0], &views[1]);
    CHECK(rc == 0, "shared-block decode rc=%d", rc);
    if(rc == 0) {
        size_t m0 = fr_compare_field(dec, 0, &views[0], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        size_t m1 = fr_compare_field(dec, 1, &views[1], yuy2,
                                     expect_pal ? &planar : NULL, print_line);
        CHECK(m0 == 0, "shared block even exact (%zu)", m0);
        CHECK(m1 == 0, "shared block odd exact (%zu)", m1);

        /* Guard gaps must stay sentinel. */
        {
            size_t touched = 0;
            for(p = 0; p < 2; p++)
                for(q = 0; q < 3; q++) {
                    int pitch = row_bytes[q] + pads[q];
                    size_t span = (size_t)(rows[q] - 1) * (size_t)pitch
                                  + (size_t)row_bytes[q];
                    size_t g0 = offsets[p][q] - 64;
                    size_t g1 = offsets[p][q] + span;
                    size_t i;
                    for(i = g0; i < offsets[p][q]; i++)
                        if(block[i] != 0x7E) touched++;
                    for(i = g1; i < g1 + 64 && i < total; i++)
                        if(block[i] != 0x7E) touched++;
                }
            CHECK(touched == 0, "shared-block guard gaps intact (%zu touched)", touched);
        }
        /* Every grid row's padding bytes inside the shared pitches also
         * remain sentinel (decoder writes only row_bytes per row). */
        {
            size_t pad_touched = 0;
            for(p = 0; p < 2; p++)
                for(q = 0; q < 3; q++) {
                    int pitch = row_bytes[q] + pads[q];
                    for(r = 0; r < rows[q]; r++) {
                        size_t rs = offsets[p][q] + (size_t)r * pitch;
                        int c;
                        for(c = row_bytes[q]; c < pitch; c++)
                            if(block[rs + c] != 0x7E) pad_touched++;
                    }
                }
            CHECK(pad_touched == 0, "shared-block row padding intact (%zu)", pad_touched);
        }
    }

    if(expect_pal) fr_planar_free(&planar);
    free(yuy2);
    free(block);
    dv_decoder_free(dec);
    free(stream);
}

int
main(void)
{
    printf("=== dv_decode_fields test suite ===\n");
    run_clip("task_support/fixtures/ntsc.dv", 0, e_dv_sample_411, 0);
    run_clip("task_support/fixtures/pal.dv",  1, e_dv_sample_420, 0);
    run_clip("task_support/fixtures/parity_ntsc.dv", 0, e_dv_sample_411, 1);
    run_clip("task_support/fixtures/parity_pal.dv",  1, e_dv_sample_420, 1);
    run_shared_buffer("task_support/fixtures/ntsc.dv", 0);
    run_shared_buffer("task_support/fixtures/pal.dv", 1);
    run_validation();
    run_rgb_regression();

    printf("=== %d checks, %d failures ===\n", g_checks, g_failures);
    if(g_failures) {
        printf("N3031_FIELD_TEST_FAILED\n");
        return 1;
    }
    printf("N3031_FIELD_TEST_OK\n");
    return 0;
}
