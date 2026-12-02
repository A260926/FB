/*
 * Copyright (c) 2022 Samsung Electronics Co., Ltd.
 * All Rights Reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 *   this list of conditions and the following disclaimer.
 *
 * - Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 *
 * - Neither the name of the copyright owner, nor the names of its contributors
 *   may be used to endorse or promote products derived from this software
 *   without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * Compressed-frame crop and retile entry point.
 *
 * The crop works on the quantized transform coefficients, never on pixels:
 *
 *   1. parse the source primary-frame PBU (PBU header + frame header,
 *      including the preserved quantization matrix and tile table);
 *   2. walk the source tile units and parse every block of the tiles that
 *      intersect the crop window (all their blocks, including those outside
 *      the window), replaying the existing APV coefficient VLC readers and
 *      DC prediction;
 *   3. run the reference inverse quantization on each retained block with
 *      the source tile QP / matrix to obtain the canonical integer
 *      dequantized coefficients;
 *   4. for the requested output QP of each component and the preserved
 *      matrix, invert the dequantization mapping once per distinct
 *      frequency parameter set (enumerating the 65536 signed 16-bit codewords
 *      once, never per coefficient) and pick the codeword that reproduces
 *      the source integer with the required tie breaking;
 *   5. rebuild the output tiles in APV component / macroblock / block
 *      order with fresh DC prediction and VLC adaptation, reusing the
 *      production VLC writers and bitstream primitives;
 *   6. write a new primary-frame PBU with updated picture size, tile grid
 *      and an always-present frame-header tile size table.
 *
 * The inverse quantization arithmetic here mirrors oapv_dquant() in
 * oapv_tq.c exactly (signed integer product, rounding shift and 16-bit
 * saturation), so the integers preserved in step 3/4 are the same ones the
 * decoder's inverse transform consumes.
 */

#include "oapv_def.h"

#define CROP_MB                 OAPV_MB_W /* 16 */
#define CROP_MAX_DIM            1024
#define CROP_MAX_QP             63
#define CROP_NUM_C              3 /* 4:2:2 has Y, Cb, Cr */
#define CROP_INV_NONE           0x7f7f7f7f

/* per-block entropy payload is far below this bound; the stress probe of
   the production VLC writers measured a 64-coefficient worst case of
   233 bytes including byte alignment */
#define CROP_BYTES_PER_BLOCK    512
#define CROP_COMP_BUF_EXTRA     256
#define CROP_FH_BUF_CAP         (1 << 16)

typedef struct {
    u8   *p;
    int   len;
    int   cap;
} crop_bytes_t;

typedef struct {
    u8                 *beg;    /* start of the 4-byte tile size field */
    int                 size;    /* tile syntax bytes after that field */
    int                 ox, oy; /* luma origin in the source frame */
    int                 ow, oh; /* luma extent, tail clipped */
    oapv_th_t           th;     /* parsed tile header */
} crop_src_tile_t;

typedef struct {
    crop_bytes_t        pay;    /* concatenated component payloads */
    int                 clen[CROP_NUM_C];
    int                 tsize;  /* 20-byte tile header + payload */
} crop_out_tile_t;

static int crop_bytes_reserve(crop_bytes_t *b, int need)
{
    if(b->len + need <= b->cap) {
        return OAPV_OK;
    }
    int nc = b->cap ? b->cap : 4096;
    while(nc < b->len + need) {
        if(nc >= (1 << 28)) {
            return OAPV_ERR_OUT_OF_MEMORY;
        }
        nc <<= 1;
    }
    u8 *np = (u8 *)oapv_mrealloc(b->p, (size_t)nc);
    if(np == NULL) {
        return OAPV_ERR_OUT_OF_MEMORY;
    }
    b->p = np;
    b->cap = nc;
    return OAPV_OK;
}

static int crop_bytes_put(crop_bytes_t *b, const void *d, int n)
{
    int ret = crop_bytes_reserve(b, n);
    if(ret != OAPV_OK) {
        return ret;
    }
    oapv_mcpy(b->p + b->len, d, (size_t)n);
    b->len += n;
    return OAPV_OK;
}

static int crop_bytes_put32be(crop_bytes_t *b, u32 v)
{
    u8 x[4];
    x[0] = (u8)(v >> 24);
    x[1] = (u8)(v >> 16);
    x[2] = (u8)(v >> 8);
    x[3] = (u8)v;
    return crop_bytes_put(b, x, 4);
}

static void crop_patch32be(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static void crop_bytes_free(crop_bytes_t *b)
{
    if(b->p != NULL) {
        oapv_mfree(b->p);
    }
    b->p = NULL;
    b->len = 0;
    b->cap = 0;
}

/* One inverse-quantized sample with the exact scalar semantics of
   oapv_dquant() (oapv_tq.c). 'm' is dq_scale[qp%6] * q_matrix[pos]. */
static int crop_dq_one(int w, int m, int shift)
{
    int lev;
    if(shift > 0) {
        int offset = 1 << (shift - 1);
        /* C right shift of a signed negative value is arithmetic on every
           supported compiler; the library relies on the same behavior. */
        lev = (w * m + offset) >> shift;
        return oapv_clip3(-32768, 32767, lev);
    }
    /* shift == 0 falls into the library's else branch with factor 1;
       shift < 0 is -1 or -2 for QP 60..63 at bit depth 10. */
    lev = oapv_clip3(-32768, 32767, w * m);
    return oapv_clip3(-32768, 32767, lev * (1 << (-shift)));
}

/* Build, for one (shift, multiplier) parameter set, the map from a
   dequantized integer y in [-32768,32767] to the winning signed 16-bit
   codeword. Enumerating codewords in the order 0, -1, +1, -2, +2, ...
   makes the first hit satisfy the tie break: smallest |w| first, then the
   numerically smaller w. The table is built once per frequency parameter
   set and reused for every block, so a 1024x1024 frame never scans 65536
   codewords per coefficient. */
static void crop_build_inv(int *inv, int shift, int m)
{
    oapv_mset(inv, 0x7f, sizeof(int) * 65536);
    for(int a = 0; a <= 32768; a++) {
        int w = (a == 0) ? 0 : -a;
        int y = crop_dq_one(w, m, shift);
        int idx = y + 32768;
        if(inv[idx] == CROP_INV_NONE) {
            inv[idx] = w;
        }
        if(a <= 32767) {
            w = a;
            y = crop_dq_one(w, m, shift);
            idx = y + 32768;
            if(inv[idx] == CROP_INV_NONE) {
                inv[idx] = w;
            }
        }
    }
}

int oapv_crop_frame(const void *src, int src_size,
                    const oapv_crop_cfg_t *cfg,
                    void *dst, int dst_capacity, int *written)
{
    int                 ret = OAPV_OK;
    int                 i, c, b;
    oapv_bs_t           bs;
    oapv_pbuh_t         pbuh;
    oapv_fh_t           fh;
    oapv_fh_t           fh2;
    oapv_tile_pos_t    *fpos = NULL;
    crop_src_tile_t    *st = NULL;
    s16                *code[CROP_NUM_C] = {NULL, NULL, NULL};
    u8                 *have[CROP_NUM_C] = {NULL, NULL, NULL};
    int                 nbx[CROP_NUM_C], nby[CROP_NUM_C], nblk[CROP_NUM_C];
    int                 crop_bx0[CROP_NUM_C], crop_by0[CROP_NUM_C];
    int                 csft_w[CROP_NUM_C] = {0, 1, 1}; /* chroma 4:2:2 */
    int                 csft_h[CROP_NUM_C] = {0, 0, 0};
    int                 inv[65536];
    u8                 *cbuf = NULL;
    int                 ccap = 0;
    u8                 *hbuf = NULL;
    crop_bytes_t        out;
    crop_out_tile_t    *ot = NULL;
    int                 nsrc = 0, src_cols = 0, src_rows = 0;
    int                 nout = 0, out_cols = 0, out_rows = 0;
    int                 W, H;
    int                 tile_off;
    int                 max_nblk = 0;
    oapve_ctx_t        *shim = NULL;
    oapve_tile_t       *shim_tiles = NULL;

    oapv_mset(&out, 0, sizeof(out));

    if(written == NULL) {
        return OAPV_ERR_INVALID_ARGUMENT;
    }
    *written = 0;

    if(src == NULL || dst == NULL || cfg == NULL ||
       src_size <= 0 || dst_capacity <= 0) {
        return OAPV_ERR_INVALID_ARGUMENT;
    }

    /* ---- configuration validation ------------------------------------ */
    if(cfg->x < 0 || cfg->y < 0 || cfg->w <= 0 || cfg->h <= 0) {
        return OAPV_ERR_INVALID_ARGUMENT;
    }
    if((cfg->x & (CROP_MB - 1)) || (cfg->y & (CROP_MB - 1)) ||
       (cfg->w & (CROP_MB - 1)) || (cfg->h & (CROP_MB - 1))) {
        return OAPV_ERR_INVALID_ARGUMENT;
    }
    if(cfg->tile_w <= 0 || cfg->tile_h <= 0 ||
       (cfg->tile_w & (CROP_MB - 1)) || (cfg->tile_h & (CROP_MB - 1)) ||
       cfg->tile_w > CROP_MAX_DIM || cfg->tile_h > CROP_MAX_DIM) {
        return OAPV_ERR_INVALID_ARGUMENT;
    }
    for(c = 0; c < CROP_NUM_C; c++) {
        if(cfg->qp[c] < 0 || cfg->qp[c] > CROP_MAX_QP) {
            return OAPV_ERR_INVALID_ARGUMENT;
        }
    }

    /* ---- parse the source PBU header and frame header ---------------- */
    oapv_bsr_init(&bs, (u8 *)src, (u32)src_size, NULL);
    ret = oapvd_vlc_pbu_header(&bs, &pbuh);
    if(ret != OAPV_OK) {
        goto out;
    }
    /* the contract is a primary-frame PBU starting at its PBU header */
    if(pbuh.pbu_type != OAPV_PBU_TYPE_PRIMARY_FRAME) {
        ret = OAPV_ERR_INVALID_ARGUMENT;
        goto out;
    }

    oapv_mset(&fh, 0, sizeof(fh));
    ret = oapvd_vlc_frame_header(&bs, &fh, NULL, 0);
    if(ret != OAPV_OK) {
        goto out;
    }

    /* ---- supported format gate: 422-10-UNCONST, no companding, ------- */
    /* ---- frame <= 1024 and 16-aligned ------------------------------- */
    if(fh.fi.profile_idc != OAPV_PROFILE_422_10_UNCONST ||
       fh.fi.chroma_format_idc != 2 ||
       fh.fi.bit_depth != 10 ||
       fh.fi.use_companding != 0) {
        ret = OAPV_ERR_UNSUPPORTED;
        goto out;
    }
    W = (int)fh.fi.frame_width;
    H = (int)fh.fi.frame_height;
    if(W <= 0 || H <= 0) {
        ret = OAPV_ERR_MALFORMED_BITSTREAM;
        goto out;
    }
    if(W > CROP_MAX_DIM || H > CROP_MAX_DIM ||
       (W & (CROP_MB - 1)) || (H & (CROP_MB - 1))) {
        ret = OAPV_ERR_UNSUPPORTED;
        goto out;
    }
    /* the crop window must lie completely inside the visible frame */
    if((long)cfg->x + cfg->w > W || (long)cfg->y + cfg->h > H) {
        ret = OAPV_ERR_INVALID_ARGUMENT;
        goto out;
    }

    /* ---- source tile grid and unit boundaries ------------------------ */
    int stw = fh.tile_width_in_mbs * CROP_MB;
    int sth = fh.tile_height_in_mbs * CROP_MB;
    src_cols = oapv_div_round_up(W, stw);
    src_rows = oapv_div_round_up(H, sth);
    nsrc = src_cols * src_rows;
    ret = oapv_validate_tile_topology(fh.fi.profile_idc, src_cols, src_rows,
                                      &nsrc);
    if(ret != OAPV_OK) {
        goto out;
    }
    /* with the format gate above, stw/sth >= 16 keeps nsrc <= 4096 */
    st = (crop_src_tile_t *)oapv_mcalloc((size_t)nsrc, sizeof(*st));
    fpos = (oapv_tile_pos_t *)oapv_mcalloc((size_t)nsrc, sizeof(*fpos));
    if(st == NULL || fpos == NULL) {
        ret = OAPV_ERR_OUT_OF_MEMORY;
        goto out;
    }

    tile_off = BSR_GET_READ_BYTE(&bs);
    for(i = 0; i < nsrc; i++) {
        u32          tsize32 = 0;
        oapv_bs_t    tbs;
        oapv_bs_t    thbs;

        if((long)tile_off + OAPV_TILE_SIZE_LEN > src_size) {
            ret = OAPV_ERR_MALFORMED_BITSTREAM;
            goto out;
        }
        oapv_bsr_init(&tbs, (u8 *)src + tile_off, OAPV_TILE_SIZE_LEN, NULL);
        ret = oapvd_vlc_tile_size(&tbs, &tsize32);
        if(ret != OAPV_OK) {
            goto out;
        }
        st[i].size = (int)tsize32;
        if((long)tile_off + OAPV_TILE_SIZE_LEN + st[i].size > src_size) {
            ret = OAPV_ERR_MALFORMED_BITSTREAM;
            goto out;
        }
        st[i].beg = (u8 *)src + tile_off;
        st[i].ox = (i % src_cols) * stw;
        st[i].oy = (i / src_cols) * sth;
        st[i].ow = (st[i].ox + stw > W) ? W - st[i].ox : stw;
        st[i].oh = (st[i].oy + sth > H) ? H - st[i].oy : sth;
        if(st[i].ow <= 0 || st[i].oh <= 0) {
            ret = OAPV_ERR_MALFORMED_BITSTREAM;
            goto out;
        }

        oapv_bsr_init(&thbs, st[i].beg + OAPV_TILE_SIZE_LEN,
                      (u32)st[i].size, NULL);
        ret = oapvd_vlc_tile_header(&thbs, CROP_NUM_C, &st[i].th,
                                    (u32)st[i].size, fh.fi.bit_depth);
        if(ret != OAPV_OK) {
            goto out;
        }
        tile_off += OAPV_TILE_SIZE_LEN + st[i].size;
    }

    /* when the frame header carries the tile size table, the table ranges
       must agree with the leading per-tile size fields, as the decoder
       requires */
    if(fh.tile_size_present_in_fh_flag) {
        oapv_bs_t bs2;
        oapv_mset(&fh2, 0, sizeof(fh2));
        oapv_bsr_init(&bs2, (u8 *)src + OAPV_PBU_HEADER_BYTE,
                      (u32)(src_size - OAPV_PBU_HEADER_BYTE), NULL);
        ret = oapvd_vlc_frame_header(&bs2, &fh2, fpos, nsrc);
        if(ret != OAPV_OK) {
            goto out;
        }
        for(i = 0; i < nsrc; i++) {
            if(fpos[i].size != st[i].size) {
                ret = OAPV_ERR_MALFORMED_BITSTREAM;
                goto out;
            }
        }
    }

    /* ---- crop block grid per component -------------------------------- */
    for(c = 0; c < CROP_NUM_C; c++) {
        nbx[c] = cfg->w >> (csft_w[c] + 3);
        nby[c] = cfg->h >> (csft_h[c] + 3);
        nblk[c] = nbx[c] * nby[c];
        crop_bx0[c] = cfg->x >> (csft_w[c] + 3);
        crop_by0[c] = cfg->y >> (csft_h[c] + 3);
        if(nbx[c] <= 0 || nby[c] <= 0) {
            ret = OAPV_ERR_INVALID_ARGUMENT;
            goto out;
        }
        code[c] = (s16 *)oapv_malloc((size_t)nblk[c] * OAPV_BLK_D * sizeof(s16));
        have[c] = (u8 *)oapv_mcalloc((size_t)nblk[c], 1);
        if(code[c] == NULL || have[c] == NULL) {
            ret = OAPV_ERR_OUT_OF_MEMORY;
            goto out;
        }
        if(nblk[c] > max_nblk) {
            max_nblk = nblk[c];
        }
    }
    ccap = CROP_COMP_BUF_EXTRA + CROP_BYTES_PER_BLOCK * max_nblk;
    cbuf = (u8 *)oapv_malloc((size_t)ccap);
    hbuf = (u8 *)oapv_malloc(CROP_FH_BUF_CAP);
    if(cbuf == NULL || hbuf == NULL) {
        ret = OAPV_ERR_OUT_OF_MEMORY;
        goto out;
    }

    /* ---- parse every block of every crop-intersecting source tile ----- */
    for(i = 0; i < nsrc; i++) {
        int tx1 = st[i].ox + st[i].ow;
        int ty1 = st[i].oy + st[i].oh;
        int cx1 = cfg->x + cfg->w;
        int cy1 = cfg->y + cfg->h;
        oapv_bs_t       hbs;
        int             kdc[CROP_NUM_C];
        int             kac[CROP_NUM_C];
        int             prev_dc[CROP_NUM_C];
        s16             dqmat[CROP_NUM_C][OAPV_BLK_D];

        /* tiles outside the crop keep only their validated header/length */
        if(!(st[i].ox < cx1 && tx1 > cfg->x &&
             st[i].oy < cy1 && ty1 > cfg->y)) {
            continue;
        }

        for(c = 0; c < CROP_NUM_C; c++) {
            int qps = st[i].th.tile_qp[c];
            u8  dqs = oapv_tbl_dq_scale[qps % 6];
            int yy, xx, cnt = 0;
            kdc[c] = OAPV_KPARAM_DC_MAX;
            kac[c] = OAPV_KPARAM_AC_MIN;
            prev_dc[c] = 0;
            for(yy = 0; yy < OAPV_BLK_H; yy++) {
                for(xx = 0; xx < OAPV_BLK_W; xx++) {
                    dqmat[c][cnt++] = (s16)(dqs * fh.q_matrix[c][yy][xx]);
                }
            }
        }

        /* re-read the tile header so the component readers chain from the
           exact byte position the production decoder uses */
        oapv_bsr_init(&hbs, st[i].beg + OAPV_TILE_SIZE_LEN,
                      (u32)st[i].size, NULL);
        ret = oapvd_vlc_tile_header(&hbs, CROP_NUM_C, &st[i].th,
                                    (u32)st[i].size, fh.fi.bit_depth);
        if(ret != OAPV_OK) {
            goto out;
        }

        for(c = 0; c < CROP_NUM_C; c++) {
            oapv_bs_t    bsc;
            int          mb_h = OAPV_MB_H >> csft_h[c];
            int          mb_w = OAPV_MB_W >> csft_w[c];
            int          le = st[i].ox >> csft_w[c];
            int          ri = (st[i].ow >> csft_w[c]) + le;
            int          to = st[i].oy >> csft_h[c];
            int          bo = (st[i].oh >> csft_h[c]) + to;
            int          y, x, j, ix;
            int          shift_s = fh.fi.bit_depth - 2 -
                                   (st[i].th.tile_qp[c] / 6);

            oapv_bsr_init(&bsc, BSR_GET_CUR(&hbs),
                          (u32)st[i].th.tile_data_size[c], NULL);

            for(y = to; y < bo; y += mb_h) {
                for(x = le; x < ri; x += mb_w) {
                    for(j = y; j < y + mb_h; j += OAPV_BLK_H) {
                        for(ix = x; ix < x + mb_w; ix += OAPV_BLK_W) {
                            s16 coef[OAPV_BLK_D];
                            int dc_diff = 0;
                            int dc;
                            int gbx = ix >> OAPV_LOG2_BLK_W;
                            int gby = j >> OAPV_LOG2_BLK_H;
                            int obx = gbx - crop_bx0[c];
                            int oby = gby - crop_by0[c];
                            int bidx;

                            oapv_mset(coef, 0, sizeof(coef));

                            ret = oapvd_vlc_dc_coef(&bsc, &dc_diff, &kdc[c]);
                            if(ret != OAPV_OK) {
                                goto out;
                            }
                            ret = oapvd_vlc_ac_coef(&bsc, coef, &kac[c]);
                            if(ret != OAPV_OK) {
                                goto out;
                            }

                            /* DC prediction, exactly as dec_block() */
                            dc = dc_diff + prev_dc[c];
                            if(dc < MIN_TX_VAL || dc > MAX_TX_VAL) {
                                ret = OAPV_ERR_MALFORMED_BITSTREAM;
                                goto out;
                            }
                            coef[0] = (s16)dc;
                            prev_dc[c] = coef[0];

                            /* canonical source dequantized integers */
                            oapv_tbl_fn_dquant[0](coef, dqmat[c],
                                                   OAPV_LOG2_BLK_W,
                                                   OAPV_LOG2_BLK_H,
                                                   (s8)shift_s);

                            if(obx >= 0 && obx < nbx[c] &&
                               oby >= 0 && oby < nby[c]) {
                                bidx = oby * nbx[c] + obx;
                                for(b = 0; b < OAPV_BLK_D; b++) {
                                    code[c][bidx * OAPV_BLK_D + b] = coef[b];
                                }
                                have[c][bidx] = 1;
                            }
                        }
                    }
                }
            }

            oapv_bsr_align8(&bsc);
            if(BSR_GET_READ_BYTE(&bsc) > st[i].th.tile_data_size[c]) {
                ret = OAPV_ERR_MALFORMED_BITSTREAM;
                goto out;
            }
            BSR_MOVE_BYTE_ALIGN(&hbs, st[i].th.tile_data_size[c]);
        }

        ret = oapvd_vlc_tile_dummy_data(&hbs);
        if(ret != OAPV_OK) {
            goto out;
        }
    }

    /* every crop block must have been harvested from exactly one tile */
    for(c = 0; c < CROP_NUM_C; c++) {
        for(b = 0; b < nblk[c]; b++) {
            if(!have[c][b]) {
                ret = OAPV_ERR_MALFORMED_BITSTREAM;
                goto out;
            }
        }
    }

    /* ---- map source dequant integers to output QP codewords ---------- */
    for(c = 0; c < CROP_NUM_C; c++) {
        int qpo = cfg->qp[c];
        int shift_o = fh.fi.bit_depth - 2 - (qpo / 6);
        u8  dqs_o = oapv_tbl_dq_scale[qpo % 6];
        int pos;

        for(pos = 0; pos < OAPV_BLK_D; pos++) {
            int qm = fh.q_matrix[c][pos >> OAPV_LOG2_BLK_W]
                                        [pos & (OAPV_BLK_W - 1)];
            int m = dqs_o * qm;
            crop_build_inv(inv, shift_o, m);
            for(b = 0; b < nblk[c]; b++) {
                int target = (int)code[c][b * OAPV_BLK_D + pos];
                int w = inv[target + 32768];
                if(w == CROP_INV_NONE) {
                    /* no signed 16-bit codeword reaches the required
                       integer under the output QP/matrix */
                    ret = OAPV_ERR_UNSUPPORTED;
                    goto out;
                }
                code[c][b * OAPV_BLK_D + pos] = (s16)w;
            }
        }
    }

    /* ---- encode the output tiles with rebuilt entropy history --------- */
    out_cols = oapv_div_round_up(cfg->w, cfg->tile_w);
    out_rows = oapv_div_round_up(cfg->h, cfg->tile_h);
    nout = out_cols * out_rows;
    ot = (crop_out_tile_t *)oapv_mcalloc((size_t)nout, sizeof(*ot));
    shim = (oapve_ctx_t *)oapv_mcalloc(1, sizeof(*shim));
    shim_tiles = (oapve_tile_t *)oapv_mcalloc((size_t)nout, sizeof(*shim_tiles));
    if(ot == NULL || shim == NULL || shim_tiles == NULL) {
        ret = OAPV_ERR_OUT_OF_MEMORY;
        goto out;
    }
    shim->num_c = CROP_NUM_C;
    shim->num_tiles = nout;
    shim->tile = shim_tiles;

    for(i = 0; i < nout; i++) {
        int tr = i / out_cols;
        int tc = i % out_cols;
        int tx = tc * cfg->tile_w;
        int ty = tr * cfg->tile_h;
        int tw = (tx + cfg->tile_w > cfg->w) ? cfg->w - tx : cfg->tile_w;
        int th = (ty + cfg->tile_h > cfg->h) ? cfg->h - ty : cfg->tile_h;

        for(c = 0; c < CROP_NUM_C; c++) {
            oapv_bs_t    ebs;
            int          kdc = OAPV_KPARAM_DC_MAX;
            int          kac = OAPV_KPARAM_AC_MIN;
            int          prev_dc = 0;
            int          mb_h = OAPV_MB_H >> csft_h[c];
            int          mb_w = OAPV_MB_W >> csft_w[c];
            int          le = tx >> csft_w[c];
            int          ri = (tw >> csft_w[c]) + le;
            int          to = ty >> csft_h[c];
            int          bo = (th >> csft_h[c]) + to;
            int          y, x, j, ix;
            int          comp_len;

            oapv_bsw_init(&ebs, cbuf, ccap, NULL);

            for(y = to; y < bo; y += mb_h) {
                for(x = le; x < ri; x += mb_w) {
                    for(j = y; j < y + mb_h; j += OAPV_BLK_H) {
                        for(ix = x; ix < x + mb_w; ix += OAPV_BLK_W) {
                            s16 coef[OAPV_BLK_D];
                            int obx = ix >> OAPV_LOG2_BLK_W;
                            int oby = j >> OAPV_LOG2_BLK_H;
                            int bidx = oby * nbx[c] + obx;
                            int dc_diff;

                            for(b = 0; b < OAPV_BLK_D; b++) {
                                coef[b] = code[c][bidx * OAPV_BLK_D + b];
                            }
                            /* fresh DC prediction chain for this tile */
                            dc_diff = (int)coef[0] - prev_dc;
                            ret = oapve_vlc_dc_coef(&ebs, dc_diff, &kdc);
                            if(ret != OAPV_OK) {
                                goto out;
                            }
                            oapve_vlc_ac_coef(&ebs, coef, &kac);
                            prev_dc = (int)coef[0];
                        }
                    }
                }
            }
            while(!bsw_is_align8(&ebs)) {
                oapv_bsw_write1(&ebs, 0);
            }
            if(oapv_bsw_sink(&ebs) == NULL || ebs.cur > ebs.end) {
                ret = OAPV_ERR_UNEXPECTED;
                goto out;
            }
            comp_len = (int)(ebs.cur - cbuf);
            if(comp_len <= 0 || comp_len > ccap) {
                ret = OAPV_ERR_UNEXPECTED;
                goto out;
            }
            ot[i].clen[c] = comp_len;
            ret = crop_bytes_put(&ot[i].pay, cbuf, comp_len);
            if(ret != OAPV_OK) {
                goto out;
            }
        }
        /* tile_header_size = 5 + num_c*(4+1) = 20 for 4:2:2 */
        ot[i].tsize = 5 + CROP_NUM_C * 5 +
                      ot[i].clen[0] + ot[i].clen[1] + ot[i].clen[2];
        shim_tiles[i].tile_size = (u32)ot[i].tsize;
    }

    /* ---- frame header for the new picture / tile grid ------------------ */
    oapv_fh_t fhout;
    oapv_bs_t hbs;
    int       hlen;
    oapv_mset(&fhout, 0, sizeof(fhout));
    fhout = fh; /* preserve profile, level, band, color description,
                   quantization matrix, capture_time_distance, ... */
    fhout.fi.frame_width = (u32)cfg->w;
    fhout.fi.frame_height = (u32)cfg->h;
    fhout.tile_width_in_mbs = cfg->tile_w / CROP_MB;
    fhout.tile_height_in_mbs = cfg->tile_h / CROP_MB;
    fhout.tile_size_present_in_fh_flag = 1; /* always carry the table */

    oapv_bsw_init(&hbs, hbuf, CROP_FH_BUF_CAP, NULL);
    oapve_vlc_pbu_header(&hbs, OAPV_PBU_TYPE_PRIMARY_FRAME, pbuh.group_id);
    ret = oapve_vlc_frame_header(&hbs, shim, &fhout);
    if(ret != OAPV_OK) {
        goto out;
    }
    if(oapv_bsw_sink(&hbs) == NULL || hbs.cur > hbs.end) {
        ret = OAPV_ERR_UNEXPECTED;
        goto out;
    }
    hlen = (int)(hbs.cur - hbuf);
    if(hlen <= 0 || hlen > CROP_FH_BUF_CAP) {
        ret = OAPV_ERR_UNEXPECTED;
        goto out;
    }
    ret = crop_bytes_put(&out, hbuf, hlen);
    if(ret != OAPV_OK) {
        goto out;
    }

    /* ---- tile units: 4-byte size + 20-byte header + components -------- */
    for(i = 0; i < nout; i++) {
        u8 thdr[20];
        thdr[0] = 0; thdr[1] = 20;                 /* tile_header_size = 20 */
        thdr[2] = (u8)((i >> 8) & 0xff);           /* tile_index u16 */
        thdr[3] = (u8)(i & 0xff);
        crop_patch32be(thdr + 4,  (u32)ot[i].clen[0]);
        crop_patch32be(thdr + 8,  (u32)ot[i].clen[1]);
        crop_patch32be(thdr + 12, (u32)ot[i].clen[2]);
        thdr[16] = (u8)cfg->qp[0];
        thdr[17] = (u8)cfg->qp[1];
        thdr[18] = (u8)cfg->qp[2];
        thdr[19] = 0; /* reserved_zero_8bits */

        ret = crop_bytes_put32be(&out, (u32)ot[i].tsize);
        if(ret != OAPV_OK) {
            goto out;
        }
        ret = crop_bytes_put(&out, thdr, sizeof(thdr));
        if(ret != OAPV_OK) {
            goto out;
        }
        ret = crop_bytes_put(&out, ot[i].pay.p, ot[i].pay.len);
        if(ret != OAPV_OK) {
            goto out;
        }
    }

    /* ---- deliver only after the whole PBU is built -------------------- */
    if(out.len > dst_capacity) {
        ret = OAPV_ERR_OUT_OF_BS_BUF;
        goto out;
    }
    oapv_mcpy(dst, out.p, (size_t)out.len);
    *written = out.len;
    ret = OAPV_OK;

out:
    if(ret != OAPV_OK && written != NULL) {
        *written = 0;
    }
    if(ot != NULL) {
        for(i = 0; i < nout; i++) {
            crop_bytes_free(&ot[i].pay);
        }
    }
    oapv_mfree(ot);
    oapv_mfree(shim_tiles);
    oapv_mfree(shim);
    crop_bytes_free(&out);
    oapv_mfree(hbuf);
    oapv_mfree(cbuf);
    for(c = 0; c < CROP_NUM_C; c++) {
        oapv_mfree(have[c]);
        oapv_mfree(code[c]);
    }
    oapv_mfree(fpos);
    oapv_mfree(st);
    return ret;
}
