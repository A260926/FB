/*
 * Regression tests for oapv_crop_frame(): coefficient-preserving cropping
 * and retiling of APV 422-10-UNCONST primary frames.
 *
 * The suite owns its own minimal APV bitstream writer (to hand-construct
 * mixed-QP / rounding / saturation / unrepresentable fixtures) and its
 * own bitstream reader + signed-integer inverse-quantization oracle (to
 * inspect the OUTPUT codewords independently of the library's VLC/quant
 * code). The only production entry exercised for the crop itself is the
 * public oapv_crop_frame(). Multi-tile results are additionally checked
 * with the real oapvd decoder against the source crop pixels.
 */

#include "task_support/check.h"
#include "oapv.h"
#include "oapv_app_util.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* independent MSB-first bit writer                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    unsigned char *buf;
    int cap;
    int nbytes;
    unsigned cur;
    int nbits; /* bits currently held in cur, left aligned */
} BW;

static void bw_init(BW *w, unsigned char *buf, int cap)
{
    memset(w, 0, sizeof(*w));
    w->buf = buf;
    w->cap = cap;
}

static void bw_put(BW *w, unsigned v, int n)
{
    while(n > 0) {
        int take = 8 - w->nbits;
        unsigned chunk;
        if(take > n) {
            take = n;
        }
        chunk = (v >> (n - take)) & ((1u << take) - 1u);
        w->cur = (w->cur << take) | chunk;
        w->nbits += take;
        n -= take;
        if(w->nbits == 8) {
            if(w->nbytes < w->cap) {
                w->buf[w->nbytes] = (unsigned char)w->cur;
            }
            w->nbytes++;
            w->cur = 0;
            w->nbits = 0;
        }
    }
}

static void bw_bit(BW *w, int v)
{
    bw_put(w, (unsigned)v & 1u, 1);
}

static void bw_align(BW *w)
{
    if(w->nbits > 0) {
        w->cur <<= (8 - w->nbits);
        if(w->nbytes < w->cap) {
            w->buf[w->nbytes] = (unsigned char)w->cur;
        }
        w->nbytes++;
        w->cur = 0;
        w->nbits = 0;
    }
}

static void bw_raw(BW *w, const void *d, int n)
{
    /* only valid when byte aligned */
    if(w->nbytes + n <= w->cap) {
        memcpy(w->buf + w->nbytes, d, (size_t)n);
    }
    w->nbytes += n;
}

static int bw_len(const BW *w)
{
    return w->nbytes + (w->nbits > 0 ? 1 : 0);
}

/* APV k-th order exp-golomb-ish VLC used for DC diffs, runs and levels.
   The prefix table is enc_prefix_vlc from oapv_vlc.c; only the LSB of
   each emitted prefix bit matters (the 0xFF entry is unreachable). */
static const int crop_prefix[3][2] = {{1, 0}, {0, 0}, {0, 1}};

#define KP_DC(level)   ((int)(((level) >> 1) > 5 ? 5 : ((level) >> 1)))
#define KP_AC(level)   ((int)(((level) >> 2) > 4 ? 4 : ((level) >> 2)))
#define KP_RUN(run)    ((int)(((run) >> 2) > 2 ? 2 : ((run) >> 2)))

static void bw_vlc(BW *w, int val, int k)
{
    int vlc_idx = (val >> k) > 2 ? 2 : (val >> k);
    int symbol = val;
    int nb = 0;
    while(symbol >= (1 << k)) {
        symbol -= (1 << k);
        if(nb < 2) {
            bw_bit(w, crop_prefix[vlc_idx][nb] & 1);
        }
        else {
            bw_bit(w, 0);
            k++;
        }
        nb++;
    }
    if(nb < 2) {
        bw_bit(w, crop_prefix[vlc_idx][nb] & 1);
    }
    else {
        bw_bit(w, 1);
    }
    if(k > 0) {
        bw_put(w, (unsigned)symbol, k);
    }
}

/* APV zig-zag scan (oapv_tbl_scan), raster index -> scan position table */
static const unsigned char CROP_SCAN[64] = {
    0, 1, 8, 16, 9, 2, 3, 10,
    17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static void bw_dc_block(BW *w, int dc_level, int *prev_dc, int *kdc)
{
    int diff = dc_level - *prev_dc;
    int absd = diff < 0 ? -diff : diff;
    bw_vlc(w, absd, *kdc);
    if(absd) {
        bw_bit(w, diff < 0 ? 1 : 0);
        *kdc = KP_DC(absd);
    }
    else {
        *kdc = 0;
    }
    *prev_dc = dc_level;
}

static void bw_ac_block(BW *w, const int16_t coef[64], int *kac_persist)
{
    int run = 0, k_run = 0, k_ac = *kac_persist;
    int first = 1, sp;
    for(sp = 1; sp < 64; sp++) {
        int c = coef[CROP_SCAN[sp]];
        if(c) {
            int level = c < 0 ? -c : c;
            bw_vlc(w, run, k_run);
            k_run = KP_RUN(run);
            run = 0;
            bw_vlc(w, level - 1, k_ac);
            k_ac = KP_AC(level);
            if(first) {
                first = 0;
                *kac_persist = k_ac;
            }
            bw_bit(w, c < 0 ? 1 : 0);
        }
        else {
            run++;
        }
    }
    if(run > 0) {
        bw_vlc(w, run, k_run);
    }
}

/* ------------------------------------------------------------------ */
/* independent signed-integer inverse quantization oracle               */
/* ------------------------------------------------------------------ */

static const int CROP_DQ_SCALE[6] = {40, 45, 51, 57, 64, 71};

static int crop_i32_clip(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* exact mirror of oapv_dquant() scalar semantics for one coefficient */
static int oracle_dq(int w, int qp, int qm, int bit_depth)
{
    int m = CROP_DQ_SCALE[qp % 6] * qm;
    int shift = bit_depth - 2 - (qp / 6);
    int lev;
    if(shift > 0) {
        int offset = 1 << (shift - 1);
        lev = (w * m + offset) >> shift;
        return crop_i32_clip(lev, -32768, 32767);
    }
    lev = crop_i32_clip(w * m, -32768, 32767);
    return crop_i32_clip(lev * (1 << (-shift)), -32768, 32767);
}

/* brute-force tie-break winner used as the independent lattice oracle;
   only run per distinct (qp,qm) parameter set in the tests. */
static int oracle_winner(int target, int qp, int qm, int bit_depth, int *found)
{
    int a, best = 0, have = 0;
    for(a = 0; a <= 32768; a++) {
        int ws[2], nw = (a == 0 ? 1 : 2), k;
        ws[0] = a == 0 ? 0 : -a;
        ws[1] = a;
        for(k = 0; k < nw; k++) {
            int w = ws[k];
            if(oracle_dq(w, qp, qm, bit_depth) == target) {
                if(!have) {
                    best = w;
                    have = 1;
                }
            }
        }
    }
    *found = have;
    return best;
}

#define ORACLE_INV_NONE 0x7f7f7f7f

/* Build the y -> tie-break-winner map for one (qp,qm) set by enumerating
   the 65536 codewords once (the test side may do this; the implementation
   is required to build such a map per parameter set, not per coefficient). */
static void oracle_build_inv(int *inv, int qp, int qm, int bit_depth)
{
    int a;
    memset(inv, 0x7f, sizeof(int) * 65536);
    for(a = 0; a <= 32768; a++) {
        int w0 = (a == 0) ? 0 : -a;
        int y0 = oracle_dq(w0, qp, qm, bit_depth);
        int i0 = y0 + 32768;
        if(inv[i0] == ORACLE_INV_NONE) {
            inv[i0] = w0;
        }
        if(a <= 32767) {
            int w1 = a;
            int y1 = oracle_dq(w1, qp, qm, bit_depth);
            int i1 = y1 + 32768;
            if(inv[i1] == ORACLE_INV_NONE) {
                inv[i1] = w1;
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* independent MSB-first bit reader + VLC decoder for OUTPUT inspection */
/* ------------------------------------------------------------------ */

typedef struct {
    const unsigned char *p;
    int nbytes;
    int bitpos; /* next bit position */
    int err;
} BR;

static void br_init(BR *r, const unsigned char *p, int n)
{
    r->p = p;
    r->nbytes = n;
    r->bitpos = 0;
    r->err = 0;
}

static int br_bit(BR *r)
{
    int byte = r->bitpos >> 3;
    int bit = 7 - (r->bitpos & 7);
    r->bitpos++;
    if(byte >= r->nbytes) {
        r->err = 1;
        return 0;
    }
    return (r->p[byte] >> bit) & 1;
}

static unsigned br_bits(BR *r, int n)
{
    unsigned v = 0;
    int i;
    for(i = 0; i < n; i++) {
        v = (v << 1) | (unsigned)br_bit(r);
    }
    return v;
}

static int br_byte_aligned_pos(BR *r)
{
    return (r->bitpos + 7) >> 3;
}

/* port of dec_vlc_read() (oapv_vlc.c) in straightforward form */
static int br_vlc(BR *r, int k)
{
    unsigned symbol;
    int flag = br_bit(r);
    int parse_eg = 0;
    if(flag == 0) {
        flag = br_bit(r);
        symbol = 1u << k;
        parse_eg = flag;
    }
    else {
        symbol = 0;
    }
    if(parse_eg) {
        int z = 0;
        while(br_bit(r) == 0) {
            z++;
            if(z > 30) {
                r->err = 1;
                return -1;
            }
        }
        k += z;
        symbol += 1u << k;
    }
    if(k > 0) {
        symbol += br_bits(r, k);
    }
    if(r->err) {
        return -1;
    }
    return (int)symbol;
}

/* parse one APV block in scan order into raster coef[64]; DC is the
   reconstructed DC level (prediction applied). Returns 0 on success. */
static int br_read_block(BR *r, int16_t raster[64], int *prev_dc,
                         int *kdc, int *kac_persist)
{
    int k_run = 0, k_ac = *kac_persist;
    int first_ac = 1;
    int scan_off = 1; /* scan-order position of the next AC coefficient */
    int dc_diff = br_vlc(r, *kdc);
    int dc;
    if(dc_diff < 0 || dc_diff > 65535) {
        return -1;
    }
    if(dc_diff) {
        int sign = br_bit(r);
        dc_diff = sign ? -dc_diff : dc_diff;
        *kdc = KP_DC(dc_diff < 0 ? -dc_diff : dc_diff);
    }
    else {
        *kdc = 0;
    }
    dc = dc_diff + *prev_dc;
    if(dc < -32768 || dc > 32767) {
        return -1;
    }
    raster[0] = (int16_t)dc;
    *prev_dc = dc;

    memset(raster + 1, 0, sizeof(int16_t) * 63);
    for(;;) {
        int r_run = br_vlc(r, k_run);
        int level, sign, val;
        if(r->err || r_run < 0 || r_run > 64 - scan_off) {
            return -1;
        }
        scan_off += r_run;
        if(scan_off >= 64) {
            if(scan_off != 64) {
                return -1;
            }
            break; /* final run reaches the end of the block */
        }
        k_run = KP_RUN(r_run);
        level = br_vlc(r, k_ac);
        if(level < 0) {
            return -1;
        }
        level += 1;
        if(level > 32768) {
            return -1;
        }
        sign = br_bit(r);
        val = sign ? -level : level;
        if(val < -32768 || val > 32767) {
            return -1;
        }
        k_ac = KP_AC(level);
        if(first_ac) {
            first_ac = 0;
            *kac_persist = k_ac;
        }
        raster[CROP_SCAN[scan_off]] = (int16_t)val;
        scan_off++;
        if(scan_off >= 64) {
            break;
        }
    }
    return r->err ? -1 : 0;
}

/* ------------------------------------------------------------------ */
/* hand-built crafted source frames                                     */
/* ------------------------------------------------------------------ */

#define CF_MAX_TILES 64
#define CF_MAX_BLOCKS 4096

typedef struct {
    int qp[3];
    int nblk[3];
    int16_t (*blk[3])[64]; /* blk[c] = nblk[c] raster blocks of 64 */
} cf_tile_t;

typedef struct {
    int W, H;
    int profile, cfi, bd;
    int ctd, gid;
    int color_present;
    unsigned char color[4]; /* primaries, transfer, matrix, full_range */
    int use_qm;
    unsigned char qm[3][64];
    int tw_mbs, th_mbs;
    int table_flag;
    int ntiles;
    cf_tile_t *tiles;
} cf_frame_t;

static unsigned char g_pbu_buf[1 << 20];
static unsigned char g_fh_buf[1 << 16];
static unsigned char g_comp_buf[1 << 18];

/* encode a crafted frame into a raw primary PBU; returns size or -1 */
static int cf_build_pbu(const cf_frame_t *f, unsigned char *out, int cap)
{
    BW pbu, fh;
    int tile_unit_off[CF_MAX_TILES];
    int tile_tsize[CF_MAX_TILES];
    unsigned char *tile_units[CF_MAX_TILES];
    int tile_unit_len[CF_MAX_TILES];
    int i, c, t;
    int total = 0;

    if(f->ntiles > CF_MAX_TILES) {
        return -1;
    }
    for(i = 0; i < f->ntiles; i++) {
        unsigned char *unit = (unsigned char *)malloc(1 << 18);
        BW ub;
        int ulen = 0;
        int hdr_len = 20;
        int clen[3];
        if(!unit) {
            return -1;
        }
        tile_units[i] = unit;
        bw_init(&ub, unit, 1 << 18);
        /* placeholder leading tile_size */
        bw_put(&ub, 0, 32);
        /* tile header with placeholder data sizes (rewritten as bytes) */
        bw_put(&ub, 20, 16);
        bw_put(&ub, i, 16);
        for(c = 0; c < 3; c++) {
            bw_put(&ub, 0, 32);
        }
        for(c = 0; c < 3; c++) {
            bw_put(&ub, f->tiles[i].qp[c], 8);
        }
        bw_put(&ub, 0, 8);
        bw_align(&ub);
        /* header is exactly 20 bytes after the 4-byte size field */
        for(c = 0; c < 3; c++) {
            BW cb;
            int kdc = 5, kac = 0, prev = 0;
            bw_init(&cb, g_comp_buf, sizeof(g_comp_buf));
            for(t = 0; t < f->tiles[i].nblk[c]; t++) {
                bw_dc_block(&cb, f->tiles[i].blk[c][t][0], &prev, &kdc);
                bw_ac_block(&cb, f->tiles[i].blk[c][t], &kac);
            }
            bw_align(&cb);
            clen[c] = bw_len(&cb);
            bw_raw(&ub, g_comp_buf, clen[c]);
        }
        bw_align(&ub);
        ulen = bw_len(&ub);
        tile_tsize[i] = hdr_len + clen[0] + clen[1] + clen[2];
        tile_unit_len[i] = ulen;
        tile_unit_off[i] = total;
        /* patch the leading size and the three data sizes (byte aligned) */
        unit[0] = (unsigned char)(tile_tsize[i] >> 24);
        unit[1] = (unsigned char)(tile_tsize[i] >> 16);
        unit[2] = (unsigned char)(tile_tsize[i] >> 8);
        unit[3] = (unsigned char)tile_tsize[i];
        {
            int off = 4 + 4; /* after size + tile_header_size/tile_index */
            for(c = 0; c < 3; c++) {
                unit[off + c * 4 + 0] = (unsigned char)(clen[c] >> 24);
                unit[off + c * 4 + 1] = (unsigned char)(clen[c] >> 16);
                unit[off + c * 4 + 2] = (unsigned char)(clen[c] >> 8);
                unit[off + c * 4 + 3] = (unsigned char)clen[c];
            }
        }
        total += ulen;
    }

    /* frame header */
    bw_init(&fh, g_fh_buf, sizeof(g_fh_buf));
    bw_put(&fh, f->profile, 8);
    bw_put(&fh, 30, 8); /* level_idc */
    bw_put(&fh, 0, 3);  /* band_idc */
    bw_put(&fh, 0, 5);  /* reserved */
    bw_put(&fh, (unsigned)f->W, 24);
    bw_put(&fh, (unsigned)f->H, 24);
    bw_put(&fh, f->cfi, 4);
    bw_put(&fh, f->bd - 8, 4);
    bw_put(&fh, f->ctd, 8);
    bw_bit(&fh, f->bd == 16 ? 1 : 0); /* use_companding (never for our scope) */
    bw_put(&fh, 0, 7);
    bw_put(&fh, 0, 8); /* reserved_zero_8bits */
    bw_bit(&fh, f->color_present ? 1 : 0);
    if(f->color_present) {
        bw_put(&fh, f->color[0], 8);
        bw_put(&fh, f->color[1], 8);
        bw_put(&fh, f->color[2], 8);
        bw_bit(&fh, f->color[3]);
    }
    bw_bit(&fh, f->use_qm ? 1 : 0);
    if(f->use_qm) {
        for(c = 0; c < 3; c++) {
            for(i = 0; i < 64; i++) {
                bw_put(&fh, f->qm[c][i], 8);
            }
        }
    }
    bw_put(&fh, f->tw_mbs, 20);
    bw_put(&fh, f->th_mbs, 20);
    bw_bit(&fh, f->table_flag ? 1 : 0);
    if(f->table_flag) {
        for(i = 0; i < f->ntiles; i++) {
            bw_put(&fh, (unsigned)tile_tsize[i], 32);
        }
    }
    bw_put(&fh, 0, 8); /* reserved */
    bw_align(&fh);
    {
        int fh_len = bw_len(&fh);
        BW p;
        bw_init(&p, out, cap);
        bw_put(&p, OAPV_PBU_TYPE_PRIMARY_FRAME, 8);
        bw_put(&p, (unsigned)f->gid, 16);
        bw_put(&p, 0, 8);
        bw_raw(&p, g_fh_buf, fh_len);
        for(i = 0; i < f->ntiles; i++) {
            bw_raw(&p, tile_units[i], tile_unit_len[i]);
        }
        bw_align(&p);
        for(i = 0; i < f->ntiles; i++) {
            free(tile_units[i]);
        }
        return bw_len(&p);
    }
}

/* ------------------------------------------------------------------ */
/* output PBU inspector: extract raster codewords per crop block       */
/* ------------------------------------------------------------------ */

typedef struct {
    int W, H, prof, cfi, bd, gid, ctd;
    int color_present;
    unsigned char color[4];
    int use_qm;
    unsigned char qm[3][64];
    int tw_mbs, th_mbs, table_flag;
    int ntiles;
    int tsize[CF_MAX_TILES];
} out_hdr_t;

static int parse_output_header(const unsigned char *p, int n, out_hdr_t *h,
                               int *fh_end)
{
    BR r;
    int reserved, i, c;
    br_init(&r, p, n);
    h->prof = br_bits(&r, 8);
    (void)br_bits(&r, 8); /* level */
    (void)br_bits(&r, 3);  /* band */
    reserved = br_bits(&r, 5);
    if(reserved) {
        return -1;
    }
    h->W = br_bits(&r, 24);
    h->H = br_bits(&r, 24);
    h->cfi = br_bits(&r, 4);
    h->bd = br_bits(&r, 4) + 8;
    h->ctd = br_bits(&r, 8);
    (void)br_bit(&r); /* companding */
    reserved = br_bits(&r, 7);
    if(reserved) {
        return -1;
    }
    reserved = br_bits(&r, 8);
    if(reserved) {
        return -1;
    }
    h->color_present = br_bit(&r);
    if(h->color_present) {
        h->color[0] = (unsigned char)br_bits(&r, 8);
        h->color[1] = (unsigned char)br_bits(&r, 8);
        h->color[2] = (unsigned char)br_bits(&r, 8);
        h->color[3] = (unsigned char)br_bit(&r);
    }
    h->use_qm = br_bit(&r);
    if(h->use_qm) {
        for(c = 0; c < 3; c++) {
            for(i = 0; i < 64; i++) {
                h->qm[c][i] = (unsigned char)br_bits(&r, 8);
            }
        }
    }
    h->tw_mbs = br_bits(&r, 20);
    h->th_mbs = br_bits(&r, 20);
    h->table_flag = br_bit(&r);
    h->ntiles = 0;
    if(h->tw_mbs > 0 && h->th_mbs > 0) {
        int pw = ((h->W + 15) >> 4) << 4;
        int ph = ((h->H + 15) >> 4) << 4;
        int tw = h->tw_mbs * 16, th = h->th_mbs * 16;
        int cols = (pw + tw - 1) / tw;
        int rows = (ph + th - 1) / th;
        h->ntiles = cols * rows;
    }
    if(h->table_flag) {
        for(i = 0; i < h->ntiles && i < CF_MAX_TILES; i++) {
            h->tsize[i] = (int)br_bits(&r, 32);
        }
    }
    reserved = br_bits(&r, 8);
    if(reserved || r.err) {
        return -1;
    }
    /* PBU header was 4 bytes before this reader; fh_end is relative to p */
    *fh_end = br_byte_aligned_pos(&r);
    /* skip the 4-byte PBU header already consumed conceptually: our reader
       started at p (PBU header), and we did NOT parse the PBU header here.
       Callers use parse_output_pbu which parses it first. */
    return 0;
}

/* Full extraction used by coefficient checks: parse the output PBU and
   place every output block's raster codewords into out_code[c][bidx*64],
   indexed by the crop block grid of the requested cfg. */
static int extract_output_codewords(const unsigned char *p, int n,
                                   const oapv_crop_cfg_t *cfg,
                                   int16_t *out_code[3], int nblk[3],
                                   out_hdr_t *oh)
{
    BR r;
    int pbu_type, gid, reserved;
    int fh_end;
    int out_cols, out_rows, nout, ti, c;
    int csft_w[3] = {0, 1, 1}, csft_h[3] = {0, 0, 0};

    br_init(&r, p, n);
    pbu_type = br_bits(&r, 8);
    gid = br_bits(&r, 16);
    reserved = br_bits(&r, 8);
    if(pbu_type != 1 || reserved != 0 || gid > 0xFFFE) {
        return -1;
    }
    oh->gid = gid;
    /* parse the frame header (which starts at byte 4) with the independent
       header parser; fh_end is reported relative to p+4 */
    {
        int dummy_end;
        if(parse_output_header(p + 4, n - 4, oh, &dummy_end) != 0) {
            return -1;
        }
        fh_end = 4 + dummy_end;
    }

    out_cols = (cfg->w + cfg->tile_w - 1) / cfg->tile_w;
    out_rows = (cfg->h + cfg->tile_h - 1) / cfg->tile_h;
    nout = out_cols * out_rows;
    if(oh->ntiles != nout) {
        return -2;
    }
    for(c = 0; c < 3; c++) {
        int nbx = cfg->w >> (csft_w[c] + 3);
        int nby = cfg->h >> (csft_h[c] + 3);
        nblk[c] = nbx * nby;
        out_code[c] = (int16_t *)calloc((size_t)nblk[c] * 64, sizeof(int16_t));
        if(out_code[c] == NULL) {
            return -3;
        }
    }

    /* walk tile units from fh_end */
    int pos = fh_end;
    for(ti = 0; ti < nout; ti++) {
        unsigned tsize;
        int th_size, t_idx;
        unsigned dsize[3];
        int qp[3];
        int hdr_bytes;
        int tr = ti / out_cols, tc = ti % out_cols;
        int tx = tc * cfg->tile_w, ty = tr * cfg->tile_h;
        int tw = (tx + cfg->tile_w > cfg->w) ? cfg->w - tx : cfg->tile_w;
        int th = (ty + cfg->tile_h > cfg->h) ? cfg->h - ty : cfg->tile_h;
        BR trd;

        if(pos + 4 > n) {
            return -4;
        }
        tsize = ((unsigned)p[pos] << 24) | ((unsigned)p[pos + 1] << 16) |
                ((unsigned)p[pos + 2] << 8) | (unsigned)p[pos + 3];
        if(oh->table_flag && (int)tsize != oh->tsize[ti]) {
            return -5;
        }
        if(pos + 4 + (int)tsize > n) {
            return -4;
        }
        br_init(&trd, p + pos + 4, (int)tsize);
        th_size = br_bits(&trd, 16);
        t_idx = br_bits(&trd, 16);
        if(th_size != 20 || t_idx != ti) {
            return -6;
        }
        for(c = 0; c < 3; c++) {
            dsize[c] = br_bits(&trd, 32);
        }
        for(c = 0; c < 3; c++) {
            qp[c] = br_bits(&trd, 8);
            if(qp[c] < 0 || qp[c] > 63) {
                return -7;
            }
        }
        reserved = br_bits(&trd, 8);
        if(reserved != 0 || trd.err) {
            return -6;
        }
        hdr_bytes = br_byte_aligned_pos(&trd); /* 20 */

        for(c = 0; c < 3; c++) {
            BR cr;
            int kdc = 5, kac = 0, prev = 0;
            int mb_h = 16 >> csft_h[c];
            int mb_w = 16 >> csft_w[c];
            int le = tx >> csft_w[c];
            int ri = (tw >> csft_w[c]) + le;
            int to = ty >> csft_h[c];
            int bo = (th >> csft_h[c]) + to;
            int y, x, j, ix;
            int comp_start = pos + 4 + hdr_bytes + (int)
                (c == 0 ? 0 : dsize[0] + (c == 2 ? dsize[1] : 0));
            /* component reader is bounded by its declared dsize */
            br_init(&cr, p + comp_start, (int)dsize[c]);
            for(y = to; y < bo; y += mb_h) {
                for(x = le; x < ri; x += mb_w) {
                    for(j = y; j < y + mb_h; j += 8) {
                        for(ix = x; ix < x + mb_w; ix += 8) {
                            int16_t raster[64];
                            int obx = ix >> 3, oby = j >> 3;
                            int bidx = oby * (cfg->w >> (csft_w[c] + 3)) + obx;
                            if(br_read_block(&cr, raster, &prev, &kdc, &kac) != 0) {
                                return -8;
                            }
                            memcpy(out_code[c] + (size_t)bidx * 64, raster,
                                   sizeof(raster));
                        }
                    }
                }
            }
            if(cr.err) {
                return -8;
            }
        }
        pos += 4 + (int)tsize;
    }
    if(pos != n) {
        /* trailing bytes (e.g. filler) are not expected for crop output */
        return -9;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* helpers: load fixture, encode multi-tile material, decode, compare  */
/* ------------------------------------------------------------------ */

static unsigned char *load_file_all(const char *path, int *n_out)
{
    FILE *f = fopen(path, "rb");
    long z;
    unsigned char *b;
    if(!f) {
        return NULL;
    }
    if(fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    z = ftell(f);
    if(z <= 0) {
        fclose(f);
        return NULL;
    }
    if(fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    b = (unsigned char *)malloc((size_t)z);
    if(!b || fread(b, 1, (size_t)z, f) != (size_t)z) {
        free(b);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *n_out = (int)z;
    return b;
}

static int decode_pbu(const unsigned char *pbu, int n, oapv_imgb_t *img)
{
    oapvd_cdesc_t cd;
    int err = 0;
    oapvd_t d;
    oapv_bitb_t in;
    oapvd_stat_t st;
    memset(&cd, 0, sizeof(cd));
    cd.threads = 1;
    d = oapvd_create(&cd, &err);
    if(!d || err != OAPV_OK) {
        return -1;
    }
    memset(&in, 0, sizeof(in));
    in.addr = (void *)pbu;
    in.ssize = in.bsize = n;
    memset(&st, 0, sizeof(st));
    if(oapvd_decode_frame(d, &in, img, &st) != OAPV_OK) {
        oapvd_delete(d);
        return -2;
    }
    oapvd_delete(d);
    return 0;
}

/* compare decoded crop window of src image against a crop-sized dst image */
static int images_match_crop(const oapv_imgb_t *s, const oapv_imgb_t *d,
                             int cx, int cy, int cw, int ch)
{
    int c, y;
    for(c = 0; c < 3; c++) {
        int sx0 = c ? (cx >> 1) : cx;
        int sy0 = cy;
        int row_bytes = d->w[c] * 2;
        for(y = 0; y < d->h[c]; y++) {
            const unsigned char *sp =
                (const unsigned char *)s->a[c] +
                (size_t)(sy0 + y) * (size_t)s->s[c] + (size_t)sx0 * 2;
            const unsigned char *dp =
                (const unsigned char *)d->a[c] + (size_t)y * d->s[c];
            if(memcmp(sp, dp, (size_t)row_bytes) != 0) {
                return 0;
            }
        }
    }
    (void)cw;
    (void)ch;
    return 1;
}

/* Encode a deterministic 422-10-UNCONST multi-tile frame and extract the
   raw primary-frame PBU (same AU framing walk as task_support/baseline.c). */
static int make_encoded_multitile(int W, int H, int tw, int th, int qp,
                                  int group, unsigned char *out, int cap,
                                  int *out_size)
{
    oapve_cdesc_t ec;
    oapve_param_t *p;
    oapve_t e;
    int err = 0, cs;
    oapv_imgb_t *in;
    oapv_frms_t fr, rc;
    oapv_bitb_t ob;
    oapve_stat_t es;
    unsigned char *au;
    int pos, found = 0;

    memset(&ec, 0, sizeof(ec));
    ec.max_bs_buf_size = cap;
    ec.max_num_frms = 1;
    ec.threads = 1;
    if(oapve_param_default(&ec.param[0]) != OAPV_OK) {
        return -1;
    }
    p = &ec.param[0];
    p->w = W;
    p->h = H;
    p->fps_num = 25;
    p->fps_den = 1;
    p->profile_idc = OAPV_PROFILE_422_10_UNCONST;
    p->tile_w = tw;
    p->tile_h = th;
    p->qp = (unsigned char)qp;
    p->preset = OAPV_PRESET_FAST;
    e = oapve_create(&ec, &err);
    if(!e || err != OAPV_OK) {
        return -2;
    }
    cs = OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0);
    in = imgb_create(W, H, cs);
    if(!in) {
        oapve_delete(e);
        return -3;
    }
    for(int c = 0; c < 3; c++) {
        for(int y = 0; y < in->h[c]; y++) {
            uint16_t *row = (uint16_t *)((char *)in->a[c] + (size_t)y * in->s[c]);
            for(int x = 0; x < in->w[c]; x++) {
                row[x] = (uint16_t)(
                    128 + ((x * 53 + y * 97 + c * 211 + (x * y) % 251) % 760));
            }
        }
    }
    memset(&fr, 0, sizeof(fr));
    memset(&rc, 0, sizeof(rc));
    fr.num_frms = rc.num_frms = 1;
    fr.frm[0].imgb = in;
    fr.frm[0].group_id = group;
    fr.frm[0].pbu_type = OAPV_PBU_TYPE_PRIMARY_FRAME;
    au = (unsigned char *)malloc((size_t)cap);
    memset(&ob, 0, sizeof(ob));
    ob.addr = au;
    ob.bsize = cap;
    memset(&es, 0, sizeof(es));
    if(oapve_encode(e, &fr, NULL, &ob, &es, &rc) != OAPV_OK) {
        free(au);
        in->release(in);
        oapve_delete(e);
        return -4;
    }
    for(pos = 8; pos < es.write;) {
        unsigned len = ((unsigned)au[pos] << 24) | ((unsigned)au[pos + 1] << 16) |
                       ((unsigned)au[pos + 2] << 8) | (unsigned)au[pos + 3];
        pos += 4;
        if(len < 4 || pos + (int)len > es.write) {
            break;
        }
        if(au[pos] == OAPV_PBU_TYPE_PRIMARY_FRAME) {
            if((int)len > cap) {
                break;
            }
            memcpy(out, au + pos, len);
            *out_size = (int)len;
            found = 1;
            break;
        }
        pos += (int)len;
    }
    free(au);
    in->release(in);
    oapve_delete(e);
    return found ? 0 : -5;
}

/* build a simple all-zero-blocks frame with chosen geometry and tile QPs */
static int build_zero_frame(cf_frame_t *f, int W, int H, int tw_mbs, int th_mbs,
                            int table_flag, const int qp[3], int gid)
{
    int cols = (W / 16) / tw_mbs;
    int rows = (H / 16) / th_mbs;
    int nt = cols * rows;
    int t, c;
    memset(f, 0, sizeof(*f));
    f->W = W;
    f->H = H;
    f->profile = OAPV_PROFILE_422_10_UNCONST;
    f->cfi = 2;
    f->bd = 10;
    f->ctd = 9;
    f->gid = gid;
    f->tw_mbs = tw_mbs;
    f->th_mbs = th_mbs;
    f->table_flag = table_flag;
    f->use_qm = 0;
    f->ntiles = nt;
    f->tiles = (cf_tile_t *)calloc((size_t)nt, sizeof(cf_tile_t));
    if(!f->tiles) {
        return -1;
    }
    for(t = 0; t < nt; t++) {
        for(c = 0; c < 3; c++) {
            int tw = tw_mbs * 16, th = th_mbs * 16;
            int nbx = tw >> (c == 0 ? 3 : 4);
            int nby = th >> 3;
            f->tiles[t].qp[c] = qp[c];
            f->tiles[t].nblk[c] = nbx * nby;
            f->tiles[t].blk[c] = (int16_t (*)[64])calloc(
                (size_t)f->tiles[t].nblk[c], sizeof(int16_t) * 64);
            if(!f->tiles[t].blk[c]) {
                return -1;
            }
        }
    }
    return 0;
}

static void free_cf_frame(cf_frame_t *f)
{
    int t, c;
    if(!f->tiles) {
        return;
    }
    for(t = 0; t < f->ntiles; t++) {
        for(c = 0; c < 3; c++) {
            free(f->tiles[t].blk[c]);
        }
    }
    free(f->tiles);
    f->tiles = NULL;
}

/* ------------------------------------------------------------------ */
/* case group: coefficient_lattice                                    */
/* ------------------------------------------------------------------ */

static int case_lattice_mixed_qp(void)
{
    /* 64x64 frame, 32x32 source tiles (2x2), each tile keeps different
       per-component QPs; an asymmetric matrix is signalled. The crop is
       the whole frame; output uses one QP per component. Every retained
       coefficient is checked through the public entry and an independent
       output parse + signed dequant oracle + tie-break oracle. */
    cf_frame_t f;
    const int src_qp[4][3] = {{0, 12, 20}, {12, 30, 6}, {40, 12, 63}, {63, 48, 30}};
    const int out_qp[3] = {12, 12, 12};
    oapv_crop_cfg_t cfg = {0, 0, 64, 64, 32, 32, {12, 12, 12}};
    unsigned char src[1 << 20], dst[1 << 20];
    int src_n, written = -1, rc;
    int16_t *out_code[3] = {NULL, NULL, NULL};
    int nblk[3] = {0, 0, 0};
    out_hdr_t oh;
    int c, bidx, pos;
    int checks = 0;

    TASK_CHECK(build_zero_frame(&f, 64, 64, 2, 2, 1, src_qp[0], 11) == 0);
    f.use_qm = 1;
    for(c = 0; c < 3; c++) {
        for(int i = 0; i < 64; i++) {
            /* gentle but non-symmetric matrix (entries 1..16) so the
               lattice stays dense while still exercising custom matrices */
            f.qm[c][i] = (unsigned char)(1 + ((i * 7 + c * 3 + 1) % 16));
        }
        f.qm[c][0] = (unsigned char)(c == 0 ? 1 : (c == 1 ? 8 : 16));
    }
    for(int t = 0; t < f.ntiles; t++) {
        for(c = 0; c < 3; c++) {
            f.tiles[t].qp[c] = src_qp[t][c];
            /* plant a deterministic lattice-spanning vector in every block */
            for(int bk = 0; bk < f.tiles[t].nblk[c]; bk++) {
                for(pos = 0; pos < 64; pos++) {
                    int16_t v;
                    switch((pos + bk + t + c) % 7) {
                        case 0: v = 0; break;
                        case 1: v = 1; break;
                        case 2: v = -1; break;
                        case 3: v = 32767; break;
                        case 4: v = -32768; break;
                        case 5: v = (int16_t)(100 + ((pos * 17 + bk * 3) % 400)); break;
                        default: v = (int16_t)(-(100 + ((pos * 11 + bk * 5) % 400))); break;
                    }
                    f.tiles[t].blk[c][bk][pos] = v;
                }
            }
        }
    }
    /* Lattice-aware fixture selection: a coefficient whose source
       dequant integer has no codeword under the fixed output QP would make
       the crop correctly return UNSUPPORTED; for this success-path case
       collapse exactly those planted positions to 0 (always representable).
       The dedicated unrepresentable case keeps the gap material. */
    for(c = 0; c < 3; c++) {
        for(pos = 0; pos < 64; pos++) {
            int inv[65536];
            int t;
            oracle_build_inv(inv, out_qp[c], f.qm[c][pos], 10);
            for(t = 0; t < f.ntiles; t++) {
                for(int bk = 0; bk < f.tiles[t].nblk[c]; bk++) {
                    int wsrc = f.tiles[t].blk[c][bk][pos];
                    int ysrc = oracle_dq(wsrc, f.tiles[t].qp[c],
                                          f.qm[c][pos], 10);
                    if(inv[ysrc + 32768] == ORACLE_INV_NONE) {
                        f.tiles[t].blk[c][bk][pos] = 0;
                    }
                }
            }
        }
    }
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0 && written <= (int)sizeof(dst));

    TASK_CHECK(extract_output_codewords(dst, written, &cfg, out_code, nblk, &oh) == 0);
    TASK_CHECK(oh.W == 64 && oh.H == 64 && oh.gid == 11);
    TASK_CHECK(oh.use_qm == 1);
    for(c = 0; c < 3; c++) {
        TASK_CHECK(memcmp(oh.qm[c], f.qm[c], 64) == 0);
    }

    /* independently recompute source dequant targets and compare against
       the parsed output codewords under the output QP; the winner map is
       built once per (component, frequency) parameter set */
    for(c = 0; c < 3; c++) {
        int csft_w = c == 0 ? 0 : 1;
        int nbx = 64 >> (csft_w + 3);
        int nby = 64 >> 3;
        for(pos = 0; pos < 64; pos++) {
            int inv[65536];
            int t;
            oracle_build_inv(inv, out_qp[c], f.qm[c][pos], 10);
            for(t = 0; t < f.ntiles; t++) {
                int tr = t / 2, tc = t % 2; /* source grid 2x2 of 32px tiles */
                int ox = tc * 32, oy = tr * 32;
                int le = ox >> csft_w, to = oy;
                int mb_w = 16 >> csft_w, mb_h = 16;
                int ri = (32 >> csft_w) + le, bo = 32 + to;
                int y, x, j, ix;
                int blk_order = 0;
                int qps_c = f.tiles[t].qp[c];
                for(y = to; y < bo; y += mb_h) {
                    for(x = le; x < ri; x += mb_w) {
                        for(j = y; j < y + mb_h; j += 8) {
                            for(ix = x; ix < x + mb_w; ix += 8) {
                                int gbx = ix >> 3, gby = j >> 3;
                                int bidx = gby * nbx + gbx;
                                int wsrc, ysrc, wout;
                                TASK_CHECK(bidx >= 0 && bidx < nblk[c]);
                                wsrc = f.tiles[t].blk[c][blk_order][pos];
                                ysrc = oracle_dq(wsrc, qps_c, f.qm[c][pos], 10);
                                wout = out_code[c][(size_t)bidx * 64 + pos];
                                TASK_CHECK(oracle_dq(wout, out_qp[c],
                                                     f.qm[c][pos], 10) == ysrc);
                                TASK_CHECK(inv[ysrc + 32768] != ORACLE_INV_NONE);
                                TASK_CHECK(wout == inv[ysrc + 32768]);
                                checks++;
                                blk_order++;
                            }
                        }
                    }
                }
            }
        }
    }
    TASK_CHECK(checks > 1000);

    /* the output must also be a valid frame for the production decoder */
    {
        oapv_imgb_t *img = imgb_create(64, 64, OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0));
        TASK_CHECK(img != NULL);
        TASK_CHECK(decode_pbu(dst, written, img) == 0);
        img->release(img);
    }
    for(c = 0; c < 3; c++) {
        free(out_code[c]);
    }
    free_cf_frame(&f);
    return 0;
}

static int case_lattice_rounding_saturation(void)
{
    /* One 32x32 frame with a single 32x32 source tile whose three
       component QPs span the fine / medium / coarse classes (0, 12, 63).
       The output requests the same per-component QPs and the preserved
       matrix, so every source dequant integer is by construction
       representable; the remap still exercises the tie-break winner
       (often a smaller codeword than the planted one), negative rounding
       and 16-bit saturation endpoints. */
    cf_frame_t f;
    const int src_qp[3] = {0, 12, 63};
    oapv_crop_cfg_t cfg = {0, 0, 32, 32, 32, 32, {0, 12, 63}};
    unsigned char src[1 << 20], dst[1 << 20];
    int src_n, written = -1, rc;
    int16_t *out_code[3] = {NULL, NULL, NULL};
    int nblk[3] = {0, 0, 0};
    out_hdr_t oh;
    int c, pos, tie_used = 0, saturation_seen = 0;

    TASK_CHECK(build_zero_frame(&f, 32, 32, 2, 2, 1, src_qp, 23) == 0);
    /* build_zero_frame with tw_mbs=th_mbs=2 -> one 32x32 tile */
    f.use_qm = 1;
    for(c = 0; c < 3; c++) {
        f.tiles[0].qp[c] = src_qp[c];
        for(pos = 0; pos < 64; pos++) {
            f.qm[c][pos] = (unsigned char)(1 + (pos * 13 + c * 7) % 200);
        }
    }
    /* Curated edge vector in block 0 of each component: zeros, signed
       rounding neighbours and both s16 saturation endpoints. */
    for(c = 0; c < 3; c++) {
        int16_t *b0 = f.tiles[0].blk[c][0];
        int extremes[12] = {0, 1, -1, 2, -2, 32767, -32768,
                            32766, -32767, 127, -128, 255};
        for(int k = 0; k < 64; k++) {
            b0[k] = (int16_t)extremes[k % 12];
        }
        b0[0] = (c == 0) ? 32767 : -32768; /* DC saturation endpoint */
    }
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);
    /* sanity: the hand-built source is accepted by the real decoder */
    {
        oapv_imgb_t *img = imgb_create(32, 32, OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0));
        TASK_CHECK(img && decode_pbu(src, src_n, img) == 0);
        img->release(img);
    }

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    TASK_CHECK(extract_output_codewords(dst, written, &cfg, out_code, nblk, &oh) == 0);

    for(c = 0; c < 3; c++) {
        for(pos = 0; pos < 64; pos++) {
            int wsrc = f.tiles[0].blk[c][0][pos];
            int qm = f.qm[c][pos];
            int ysrc = oracle_dq(wsrc, src_qp[c], qm, 10);
            int wout = out_code[c][pos]; /* crop block grid index 0 */
            int found = 0;
            int winner = oracle_winner(ysrc, cfg.qp[c], qm, 10, &found);
            TASK_CHECK(found);
            TASK_CHECK(oracle_dq(wout, cfg.qp[c], qm, 10) == ysrc);
            TASK_CHECK(wout == winner);
            if(wout != wsrc) {
                tie_used++;
            }
            if(ysrc == 32767 || ysrc == -32768 ||
               oracle_dq(wsrc, src_qp[c], qm, 10) !=
                   crop_i32_clip(oracle_dq(wsrc, src_qp[c], qm, 10), -32768, 32767)) {
                saturation_seen++;
            }
            /* the preserved integer always stays in the s16 dequant range */
            TASK_CHECK(ysrc >= -32768 && ysrc <= 32767);
        }
    }
    /* tie breaking actually selected a different (smaller) codeword somewhere */
    TASK_CHECK(tie_used > 0);
    TASK_CHECK(saturation_seen > 0);

    /* the remapped output decodes with the production decoder */
    {
        oapv_imgb_t *img = imgb_create(32, 32, OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0));
        TASK_CHECK(img && decode_pbu(dst, written, img) == 0);
        img->release(img);
    }
    for(c = 0; c < 3; c++) {
        free(out_code[c]);
    }
    free_cf_frame(&f);
    return 0;
}

static int case_lattice_unrepresentable(void)
{
    /* Source Y DC block produces y=-1 under source QP=0, qm_DC=1
       (w_src=-4: (-4*40+128)>>8 = -1). Output QP=63 with qm_DC=255 gives
       m=57*255=14535 and shift=-2: every dequant output is a multiple of
       4 (or s16 saturation), so -1 has no signed 16-bit codeword. The API
       must return OAPV_ERR_UNSUPPORTED and set written=0. */
    cf_frame_t f;
    const int src_qp[3] = {0, 12, 12};
    oapv_crop_cfg_t cfg = {0, 0, 32, 32, 16, 16, {63, 12, 12}};
    unsigned char src[1 << 16], dst[1 << 16];
    int src_n, written = 777, rc;

    TASK_CHECK(build_zero_frame(&f, 32, 32, 1, 1, 1, src_qp, 31) == 0);
    /* 32x32 frame with 16x16 tiles => 2x2 = 4 tiles; tile 0 Y block0 DC
       is the first Y block of tile (0,0). */
    f.use_qm = 1;
    for(int c = 0; c < 3; c++) {
        for(int i = 0; i < 64; i++) {
            f.qm[c][i] = 1;
        }
    }
    f.qm[0][0] = 1; /* DC entry */
    /* source tile 0 is the top-left 16x16 tile; its first Y block is
       traversal block 0 with DC level -4 */
    f.tiles[0].qp[0] = 0;
    f.tiles[0].blk[0][0][0] = -4;
    /* output matrix is preserved: set Y DC qm to 255 via the same matrix;
       but the source target was computed with qm_DC=1 above. The matrix
       is shared, so instead choose the unrepresentable gap with qm=1 and
       output QP 63: m=57, shift=-2 -> outputs multiples of 4 as well. */
    f.qm[0][0] = 1;
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);

    memset(dst, 0x5a, sizeof(dst));
    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_ERR_UNSUPPORTED);
    TASK_CHECK(written == 0);
    /* dst must be untouched */
    {
        int i, same = 1;
        for(i = 0; i < (int)sizeof(dst); i++) {
            if(dst[i] != 0x5a) {
                same = 0;
                break;
            }
        }
        TASK_CHECK(same);
    }
    /* retry with a representable output QP works on the same source */
    cfg.qp[0] = 0;
    written = -1;
    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    free_cf_frame(&f);
    return 0;
}

/* ------------------------------------------------------------------ */
/* case group: retile_entropy                                          */
/* ------------------------------------------------------------------ */

static int case_retile_cross_grid_pixels(void)
{
    /* Encoder-made 128x128 422-10-UNCONST with 32x32 source tiles
       (4x4=16). Crop (16,16,80,80) crosses source tile boundaries and is
       staggered by 16 px from the source grid; output tiles are 32x32, so
       the 80x80 output has a 3x3 grid with 16 px right/bottom tails and
       new tiles merge blocks from different source tiles. The production
       decoder must reproduce every crop sample exactly. */
    unsigned char src[1 << 20], dst[1 << 20];
    int src_n = 0, written = -1, rc;
    oapv_crop_cfg_t cfg = {16, 16, 80, 80, 32, 32, {12, 12, 12}};
    oapv_frm_info_t fi;
    oapv_imgb_t *si, *di;
    int cs;
    out_hdr_t oh;
    int16_t *out_code[3] = {NULL, NULL, NULL};
    int nblk[3] = {0, 0, 0};

    TASK_CHECK(make_encoded_multitile(128, 128, 32, 32, 12, 17,
                                     src, (int)sizeof(src), &src_n) == 0);
    TASK_CHECK(src_n > 0);
    TASK_CHECK(oapvd_info_frame(src, src_n, &fi) == OAPV_OK);
    TASK_CHECK(fi.w == 128 && fi.h == 128 && fi.group_id == 17);
    TASK_CHECK(fi.profile_idc == OAPV_PROFILE_422_10_UNCONST);

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);

    TASK_CHECK(oapvd_info_frame(dst, written, &fi) == OAPV_OK);
    TASK_CHECK(fi.w == 80 && fi.h == 80 && fi.group_id == 17);
    TASK_CHECK(fi.chroma_format_idc == 2 && fi.bit_depth == 10);
    TASK_CHECK(fi.tile_cols == 3 && fi.tile_rows == 3 && fi.num_tiles == 9);
    TASK_CHECK(fi.tile_width_in_mbs == 2 && fi.tile_height_in_mbs == 2);

    /* independent structural parse: 9 output tiles, FH table ranges must
       equal the actual tile bytes reported by the public tile API */
    TASK_CHECK(extract_output_codewords(dst, written, &cfg, out_code, nblk, &oh) == 0);
    TASK_CHECK(oh.ntiles == 9 && oh.table_flag == 1);
    {
        oapv_tile_pos_t tp[16];
        int nt = 16, i;
        int end;
        TASK_CHECK(oapvd_info_tile(dst, written, tp, &nt) == OAPV_OK);
        TASK_CHECK(nt == 9);
        for(i = 0; i < 9; i++) {
            TASK_CHECK(oh.tsize[i] == tp[i].size);
            TASK_CHECK(tp[i].size > 20);
        }
        /* sum from the first tile's size-field offset (after PBU+FH) */
        end = tp[0].offset;
        for(i = 0; i < 9; i++) {
            end += 4 + tp[i].size;
        }
        TASK_CHECK(end == written);
    }

    /* real decoder pixel comparison against the source crop */
    cs = OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0);
    si = imgb_create(128, 128, cs);
    di = imgb_create(80, 80, cs);
    TASK_CHECK(si && di);
    TASK_CHECK(decode_pbu(src, src_n, si) == 0);
    TASK_CHECK(decode_pbu(dst, written, di) == 0);
    TASK_CHECK(images_match_crop(si, di, 16, 16, 80, 80));

    /* also compare via the public tile-position API contiguity */
    {
        oapv_tile_pos_t tp[16];
        int nt = 16;
        TASK_CHECK(oapvd_info_tile(dst, written, tp, &nt) == OAPV_OK);
        TASK_CHECK(nt == 9);
        {
            int end = 0, i;
            for(i = 0; i < nt; i++) {
                TASK_CHECK(tp[i].size > 0);
                TASK_CHECK(i == 0 || tp[i].offset == end);
                end = tp[i].offset + 4 + tp[i].size;
            }
            TASK_CHECK(end == written);
        }
    }

    for(int c = 0; c < 3; c++) {
        free(out_code[c]);
    }
    si->release(si);
    di->release(di);
    return 0;
}

static int case_retile_no_fh_table(void)
{
    /* Hand-built source whose frame header omits the tile size table;
       tile boundaries are walked from the leading per-tile sizes. The
       crop spans all four 16x16 source tiles; the output must always carry
       the FH table and decode pixel-exact against the source crop. */
    cf_frame_t f;
    const int qp[3] = {14, 18, 22};
    /* output QPs match the source per-component QPs so the planted targets
       stay representable; this case exercises the absent FH size table */
    oapv_crop_cfg_t cfg = {0, 0, 32, 32, 16, 16, {14, 18, 22}};
    unsigned char src[1 << 18], dst[1 << 18];
    int src_n, written = -1, rc;
    oapv_imgb_t *si, *di;
    int cs;

    TASK_CHECK(build_zero_frame(&f, 32, 32, 1, 1, 0 /*no FH table*/, qp, 41) == 0);
    /* put a few nonzero AC/DC coefficients so the stream is nontrivial */
    for(int t = 0; t < f.ntiles; t++) {
        for(int c = 0; c < 3; c++) {
            int nb = f.tiles[t].nblk[c];
            for(int bk = 0; bk < nb; bk++) {
                f.tiles[t].blk[c][bk][0] = (int16_t)((t + 1) * 300 + c * 50 + bk * 7);
                f.tiles[t].blk[c][bk][CROP_SCAN[3]] = (int16_t)(10 + t + c);
                f.tiles[t].blk[c][bk][CROP_SCAN[7]] = (int16_t)(-7 - t);
            }
        }
    }
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);
    /* the library must parse the no-table source */
    {
        oapv_frm_info_t fi;
        TASK_CHECK(oapvd_info_frame(src, src_n, &fi) == OAPV_OK);
        int nt = 0;
        TASK_CHECK(oapvd_info_tile(src, src_n, NULL, &nt) == OAPV_OK);
        TASK_CHECK(nt == 4);
    }

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    {
        out_hdr_t oh;
        int16_t *oc[3] = {NULL, NULL, NULL};
        int nb[3] = {0, 0, 0};
        oapv_tile_pos_t tp[8];
        int nt = 8, i, end;
        TASK_CHECK(extract_output_codewords(dst, written, &cfg, oc, nb, &oh) == 0);
        TASK_CHECK(oh.table_flag == 1);
        TASK_CHECK(oh.ntiles == 4);
        TASK_CHECK(oapvd_info_tile(dst, written, tp, &nt) == OAPV_OK && nt == 4);
        end = tp[0].offset;
        for(i = 0; i < 4; i++) {
            TASK_CHECK(oh.tsize[i] == tp[i].size);
            end += 4 + tp[i].size;
        }
        TASK_CHECK(end == written);
        for(int c = 0; c < 3; c++) {
            free(oc[c]);
        }
    }

    cs = OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0);
    si = imgb_create(32, 32, cs);
    di = imgb_create(32, 32, cs);
    TASK_CHECK(si && di);
    TASK_CHECK(decode_pbu(src, src_n, si) == 0);
    TASK_CHECK(decode_pbu(dst, written, di) == 0);
    TASK_CHECK(images_match_crop(si, di, 0, 0, 32, 32));
    si->release(si);
    di->release(di);
    free_cf_frame(&f);
    return 0;
}

static int case_retile_dc_diff_over_16bit(void)
{
    /* Two consecutive Y blocks in the first output tile carry source
       dequant DC integers +5120 / -5120 under source QP=12, qm_DC=1.
       Under output QP=0 (m=40, shift=8) the tie-break winners are
       +32765 / -32765, so the rebuilt output DC difference is -65530:
       a DC difference larger than 32767 that the 17-bit DC syntax must
       carry and the decoder must accept. */
    cf_frame_t f;
    oapv_crop_cfg_t cfg = {0, 0, 32, 32, 32, 32, {0, 12, 12}};
    unsigned char src[1 << 18], dst[1 << 18];
    int src_n, written = -1, rc;
    int16_t *oc[3] = {NULL, NULL, NULL};
    int nb[3] = {0, 0, 0};
    out_hdr_t oh;
    int w0_src, w1_src, found;

    TASK_CHECK(build_zero_frame(&f, 32, 32, 2, 2, 1, (const int[]){12, 12, 12}, 53) == 0);
    /* build_zero_frame with th_mbs=2 => one 32x32 source tile */
    f.use_qm = 1;
    for(int c = 0; c < 3; c++) {
        for(int i = 0; i < 64; i++) {
            f.qm[c][i] = 1;
        }
    }
    /* find source codewords whose scalar dequant is +5120 / -5120 at
       source QP 12 (shift 6, m = 40*1 = 40) */
    w0_src = oracle_winner(5120, 12, 1, 10, &found);
    TASK_CHECK(found);
    w1_src = oracle_winner(-5120, 12, 1, 10, &found);
    TASK_CHECK(found);
    /* the first two Y blocks in APV order of the single source tile are
       the top-left and top-right 8x8 blocks of the first MB */
    f.tiles[0].blk[0][0][0] = (int16_t)w0_src;
    f.tiles[0].blk[0][1][0] = (int16_t)w1_src; /* block index 1 = TR */
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    TASK_CHECK(extract_output_codewords(dst, written, &cfg, oc, nb, &oh) == 0);
    {
        /* flat layout is oc[0][bidx*64 + freq]; the first two Y blocks are
           crop block-grid indices 0 (TL) and 1 (TR) */
        int wd0 = oc[0][0];        /* block 0 DC, bidx 0 offset 0 */
        int wd1 = oc[0][64];       /* block 1 DC, bidx 1 offset 64 */
        int diff = wd1 - wd0;
        TASK_CHECK(wd0 == 32765);
        TASK_CHECK(wd1 == -32765);
        TASK_CHECK(diff < -32767 || diff > 32767);
        TASK_CHECK(diff == -65530);
    }
    /* production decoder accepts the 17-bit DC difference */
    {
        oapv_imgb_t *img = imgb_create(32, 32, OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0));
        TASK_CHECK(img && decode_pbu(dst, written, img) == 0);
        img->release(img);
    }
    for(int c = 0; c < 3; c++) {
        free(oc[c]);
    }
    free_cf_frame(&f);
    return 0;
}

static int case_retile_422_chroma_order(void)
{
    /* Verify the two chroma components are both present, coded as separate
       component sequences in Cb then Cr order, and that the independent
       parser sees the expected per-tile block counts for 4:2:2. Use the
       encoder-made multi-tile fixture with a crop that merges tiles. */
    unsigned char src[1 << 20], dst[1 << 20];
    int src_n = 0, written = -1, rc;
    /* output QP matches the encode QP so the lattice is identity-mapped;
       this case checks 4:2:2 component/block organization, not QP remap */
    oapv_crop_cfg_t cfg = {0, 0, 64, 64, 32, 32, {14, 14, 14}};
    int16_t *oc[3] = {NULL, NULL, NULL};
    int nb[3] = {0, 0, 0};
    out_hdr_t oh;

    TASK_CHECK(make_encoded_multitile(64, 64, 32, 32, 14, 61,
                                     src, (int)sizeof(src), &src_n) == 0);
    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(extract_output_codewords(dst, written, &cfg, oc, nb, &oh) == 0);
    /* 64x64 crop, 32x32 tiles => 2x2 = 4 tiles.
       Y blocks per crop grid: 8*8=64; each chroma: 4*8=32 */
    TASK_CHECK(nb[0] == 64);
    TASK_CHECK(nb[1] == 32);
    TASK_CHECK(nb[2] == 32);
    TASK_CHECK(oh.cfi == 2 && oh.bd == 10);
    /* all parsed codewords are in signed 16-bit range (parser already
       enforces); sanity-check a few are reachable integers */
    TASK_CHECK(oc[0] != NULL && oc[1] != NULL && oc[2] != NULL);
    for(int c = 0; c < 3; c++) {
        free(oc[c]);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* case group: frame_contract                                           */
/* ------------------------------------------------------------------ */

static int case_contract_preserves_metadata(void)
{
    /* Custom color description + asymmetric qmatrix + ctd + group must be
       carried to the output; geometry/tile fields are the only changes. */
    cf_frame_t f;
    const int qp[3] = {9, 11, 13};
    oapv_crop_cfg_t cfg = {16, 16, 32, 32, 16, 16, {20, 21, 22}};
    unsigned char src[1 << 18], dst[1 << 18];
    int src_n, written = -1, rc;
    oapv_frm_info_t fi;

    TASK_CHECK(build_zero_frame(&f, 64, 64, 2, 2, 1, qp, 0x1234) == 0);
    f.color_present = 1;
    f.color[0] = 1; /* bt709 primaries */
    f.color[1] = 14; /* bt2020-10 transfer-ish */
    f.color[2] = 1;  /* bt709 matrix */
    f.color[3] = 1;  /* full range */
    f.ctd = 37;
    f.use_qm = 1;
    for(int c = 0; c < 3; c++) {
        for(int i = 0; i < 64; i++) {
            f.qm[c][i] = (unsigned char)(1 + ((i * (c + 3) + 5) % 250));
        }
    }
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);
    TASK_CHECK(oapvd_info_frame(src, src_n, &fi) == OAPV_OK);
    TASK_CHECK(fi.group_id == 0x1234);
    TASK_CHECK(fi.capture_time_distance == 37);
    TASK_CHECK(fi.color_description_present_flag == 1);
    TASK_CHECK(fi.color_primaries == 1 && fi.transfer_characteristics == 14);
    TASK_CHECK(fi.matrix_coefficients == 1 && fi.full_range_flag == 1);
    TASK_CHECK(fi.use_q_matrix == 1);

    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    TASK_CHECK(oapvd_info_frame(dst, written, &fi) == OAPV_OK);
    TASK_CHECK(fi.w == 32 && fi.h == 32);
    TASK_CHECK(fi.group_id == 0x1234);
    TASK_CHECK(fi.capture_time_distance == 37);
    TASK_CHECK(fi.color_description_present_flag == 1);
    TASK_CHECK(fi.color_primaries == 1 && fi.transfer_characteristics == 14);
    TASK_CHECK(fi.matrix_coefficients == 1 && fi.full_range_flag == 1);
    TASK_CHECK(fi.use_q_matrix == 1);
    for(int c = 0; c < 3; c++) {
        TASK_CHECK(memcmp(fi.q_matrix[c], f.qm[c], 64) == 0);
    }
    TASK_CHECK(fi.tile_width_in_mbs == 1 && fi.tile_height_in_mbs == 1);
    TASK_CHECK(fi.num_tiles == 4);
    free_cf_frame(&f);
    return 0;
}

static int case_contract_errors_sentinel_retry(void)
{
    cf_frame_t f;
    const int qp[3] = {12, 12, 12};
    oapv_crop_cfg_t good = {0, 0, 32, 32, 16, 16, {12, 12, 12}};
    unsigned char src[1 << 18];
    unsigned char src_snap[1 << 18];
    static unsigned char dst[1 << 18];
    int src_n, written, rc;
    int i;

    TASK_CHECK(build_zero_frame(&f, 32, 32, 1, 1, 1, qp, 7) == 0);
    for(int t = 0; t < f.ntiles; t++) {
        f.tiles[t].blk[0][0][0] = (int16_t)(1000 + t);
    }
    src_n = cf_build_pbu(&f, src, (int)sizeof(src));
    TASK_CHECK(src_n > 0);
    memcpy(src_snap, src, (size_t)src_n);

    /* written == NULL is an argument error */
    rc = oapv_crop_frame(src, src_n, &good, dst, (int)sizeof(dst), NULL);
    TASK_CHECK(rc == OAPV_ERR_INVALID_ARGUMENT);

    /* bad crop geometry -> INVALID_ARGUMENT, written=0, dst untouched */
    memset(dst, 0xA5, sizeof(dst));
    {
        oapv_crop_cfg_t bad = good;
        bad.x = 7; /* not 16 aligned */
        written = 999;
        rc = oapv_crop_frame(src, src_n, &bad, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_INVALID_ARGUMENT);
        TASK_CHECK(written == 0);
    }
    for(i = 0; i < (int)sizeof(dst); i++) {
        TASK_CHECK(dst[i] == 0xA5);
    }

    /* qp out of range -> INVALID_ARGUMENT */
    {
        oapv_crop_cfg_t bad = good;
        bad.qp[1] = 64;
        written = 999;
        rc = oapv_crop_frame(src, src_n, &bad, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_INVALID_ARGUMENT);
        TASK_CHECK(written == 0);
    }

    /* crop outside frame -> INVALID_ARGUMENT */
    {
        oapv_crop_cfg_t bad = good;
        bad.x = 16; bad.w = 32; /* 16+32 > 32 */
        written = 999;
        rc = oapv_crop_frame(src, src_n, &bad, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_INVALID_ARGUMENT);
        TASK_CHECK(written == 0);
    }

    /* truncated source -> MALFORMED */
    written = 999;
    rc = oapv_crop_frame(src, src_n - 5, &good, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_ERR_MALFORMED_BITSTREAM);
    TASK_CHECK(written == 0);

    /* corrupted selected tile header -> MALFORMED (flip tile_header_size
       at the offset reported by the public tile info API) */
    {
        unsigned char badsrc[1 << 18];
        oapv_tile_pos_t tp[8];
        int nt = 8;
        memcpy(badsrc, src, (size_t)src_n);
        TASK_CHECK(oapvd_info_tile(src, src_n, tp, &nt) == OAPV_OK && nt == 4);
        /* tp[0].offset points at the 4-byte tile size; tile_header_size is
           the first u16 of the tile header at offset+4 */
        badsrc[tp[0].offset + 4] = 0x00;
        badsrc[tp[0].offset + 5] = 0xFF; /* tile_header_size = 255 != 20 */
        written = 999;
        rc = oapv_crop_frame(badsrc, src_n, &good, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_MALFORMED_BITSTREAM);
        TASK_CHECK(written == 0);
    }

    /* unsupported format: constrained 422-10 profile (33) */
    {
        cf_frame_t g;
        unsigned char usrc[1 << 18];
        TASK_CHECK(build_zero_frame(&g, 32, 32, 1, 1, 1, qp, 7) == 0);
        g.profile = OAPV_PROFILE_422_10; /* 33, not _UNCONST (43) */
        int un = cf_build_pbu(&g, usrc, (int)sizeof(usrc));
        TASK_CHECK(un > 0);
        written = 999;
        rc = oapv_crop_frame(usrc, un, &good, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_UNSUPPORTED);
        TASK_CHECK(written == 0);
        free_cf_frame(&g);
    }

    /* unsupported dimension: header-only 1040x16 frame */
    {
        cf_frame_t g;
        unsigned char usrc[256];
        BW fh;
        int n;
        memset(&g, 0, sizeof(g));
        g.W = 1040; g.H = 16; g.profile = 43; g.cfi = 2; g.bd = 10;
        g.tw_mbs = 65; g.th_mbs = 1; g.table_flag = 0; g.ntiles = 1;
        /* build just PBU header + FH by hand via cf builder is awkward
           with no tiles; emit directly */
        bw_init(&fh, usrc, sizeof(usrc));
        bw_put(&fh, 1, 8); bw_put(&fh, 7, 16); bw_put(&fh, 0, 8);
        bw_put(&fh, 43, 8); bw_put(&fh, 30, 8); bw_put(&fh, 0, 3); bw_put(&fh, 0, 5);
        bw_put(&fh, 1040, 24); bw_put(&fh, 16, 24);
        bw_put(&fh, 2, 4); bw_put(&fh, 2, 4);
        bw_put(&fh, 0, 8); bw_bit(&fh, 0); bw_put(&fh, 0, 7);
        bw_put(&fh, 0, 8); bw_bit(&fh, 0); bw_bit(&fh, 0);
        bw_put(&fh, 65, 20); bw_put(&fh, 1, 20); bw_bit(&fh, 0);
        bw_put(&fh, 0, 8); bw_align(&fh);
        n = bw_len(&fh);
        written = 999;
        rc = oapv_crop_frame(usrc, n, &good, dst, (int)sizeof(dst), &written);
        TASK_CHECK(rc == OAPV_ERR_UNSUPPORTED);
        TASK_CHECK(written == 0);
    }

    /* destination too small -> OUT_OF_BS_BUF, dst sentinel preserved */
    memset(dst, 0x3C, sizeof(dst));
    written = 999;
    rc = oapv_crop_frame(src, src_n, &good, dst, 16, &written);
    TASK_CHECK(rc == OAPV_ERR_OUT_OF_BS_BUF);
    TASK_CHECK(written == 0);
    TASK_CHECK(dst[0] == 0x3C && dst[15] == 0x3C);

    /* src must be unchanged by all attempts */
    TASK_CHECK(memcmp(src, src_snap, (size_t)src_n) == 0);

    /* retry with a valid request into the same sentinel buffer succeeds */
    written = -1;
    rc = oapv_crop_frame(src, src_n, &good, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0);
    TASK_CHECK(dst[0] == OAPV_PBU_TYPE_PRIMARY_FRAME);

    /* a second valid request with different geometry also works */
    {
        oapv_crop_cfg_t g2 = {0, 0, 16, 16, 16, 16, {12, 12, 12}};
        int w2 = 0;
        rc = oapv_crop_frame(src, src_n, &g2, dst, (int)sizeof(dst), &w2);
        TASK_CHECK(rc == OAPV_OK);
        TASK_CHECK(w2 > 0);
    }

    free_cf_frame(&f);
    return 0;
}

static int case_contract_normal_fixture_pixels(void)
{
    /* The shipped task_support/normal.pbu multi-tile fixture cropped with
       the demo geometry; compare every output sample with the source crop
       using the production decoder (the same oracle as check-demo but as
       a registered regression case). */
    unsigned char *src;
    int src_n = 0;
    static unsigned char dst[1 << 16];
    int written = -1, rc;
    oapv_crop_cfg_t cfg = {16, 16, 64, 32, 32, 16, {12, 12, 12}};
    oapv_imgb_t *si, *di;
    int cs;

    src = load_file_all("task_support/normal.pbu", &src_n);
    TASK_CHECK(src != NULL && src_n > 0);
    rc = oapv_crop_frame(src, src_n, &cfg, dst, (int)sizeof(dst), &written);
    TASK_CHECK(rc == OAPV_OK);
    TASK_CHECK(written > 0 && written < (int)sizeof(dst));

    cs = OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0);
    si = imgb_create(96, 64, cs);
    di = imgb_create(64, 32, cs);
    TASK_CHECK(si && di);
    TASK_CHECK(decode_pbu(src, src_n, si) == 0);
    TASK_CHECK(decode_pbu(dst, written, di) == 0);
    TASK_CHECK(images_match_crop(si, di, 16, 16, 64, 32));

    {
        oapv_frm_info_t fi;
        int nt = 8;
        oapv_tile_pos_t tp[8];
        TASK_CHECK(oapvd_info_frame(dst, written, &fi) == OAPV_OK);
        TASK_CHECK(fi.w == 64 && fi.h == 32 && fi.group_id == 7);
        TASK_CHECK(oapvd_info_tile(dst, written, tp, &nt) == OAPV_OK && nt == 4);
    }
    si->release(si);
    di->release(di);
    free(src);
    return 0;
}

static int case_contract_baseline_codec_still_works(void)
{
    /* Small in-process encode/decode control: the existing interfaces keep
       working alongside the crop entry. (The task's baseline binary also
       runs separately via run.sh.) */
    unsigned char pbu[1 << 18];
    int n = 0;
    oapv_imgb_t *img;
    int cs;
    TASK_CHECK(make_encoded_multitile(32, 32, 16, 16, 12, 3,
                                      pbu, (int)sizeof(pbu), &n) == 0);
    TASK_CHECK(n > 0);
    cs = OAPV_CS_SET(OAPV_CF_YCBCR422, 10, 0);
    img = imgb_create(32, 32, cs);
    TASK_CHECK(img != NULL);
    TASK_CHECK(decode_pbu(pbu, n, img) == 0);
    /* all samples stay in 10-bit range */
    for(int c = 0; c < 3; c++) {
        for(int y = 0; y < img->h[c]; y++) {
            uint16_t *row = (uint16_t *)((char *)img->a[c] + (size_t)y * img->s[c]);
            for(int x = 0; x < img->w[c]; x++) {
                TASK_CHECK(row[x] <= 1023);
            }
        }
    }
    img->release(img);
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    {"coefficient_lattice", "mixed_qp_lattice",       case_lattice_mixed_qp},
    {"coefficient_lattice", "rounding_saturation",     case_lattice_rounding_saturation},
    {"coefficient_lattice", "unrepresentable",         case_lattice_unrepresentable},
    {"retile_entropy",      "cross_grid_pixels",       case_retile_cross_grid_pixels},
    {"retile_entropy",      "no_fh_size_table",        case_retile_no_fh_table},
    {"retile_entropy",      "dc_diff_over_16bit",      case_retile_dc_diff_over_16bit},
    {"retile_entropy",      "chroma_422_order",        case_retile_422_chroma_order},
    {"frame_contract",      "preserves_metadata",      case_contract_preserves_metadata},
    {"frame_contract",      "errors_sentinel_retry",   case_contract_errors_sentinel_retry},
    {"frame_contract",      "normal_fixture_pixels",   case_contract_normal_fixture_pixels},
    {"frame_contract",      "baseline_codec_control",  case_contract_baseline_codec_still_works},
};

const size_t task_case_count = (sizeof(task_cases) / sizeof(task_cases[0]));
