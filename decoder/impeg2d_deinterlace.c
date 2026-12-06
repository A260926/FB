/******************************************************************************
 *
 * Copyright (C) 2015 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at:
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 *****************************************************************************
 * Originally developed and contributed by Ittiam Systems Pvt. Ltd, Bangalore
*/
#include <stdio.h>
#include <string.h>
#include "iv_datatypedef.h"
#include "iv.h"

#include "icv.h"
#include "ideint.h"
#include "ideint_defs.h"

#include "impeg2_buf_mgr.h"
#include "impeg2_disp_mgr.h"
#include "impeg2_defs.h"
#include "impeg2_platform_macros.h"
#include "impeg2_inter_pred.h"
#include "impeg2_idct.h"
#include "impeg2_globals.h"
#include "impeg2_format_conv.h"
#include "impeg2_macros.h"

#include "impeg2d.h"
#include "impeg2d_bitstream.h"
#include "impeg2d_structs.h"
#include "impeg2d_globals.h"
#include "impeg2d_mc.h"
#include "impeg2d_pic_proc.h"
#include "impeg2d_deinterlace.h"

typedef struct
{
    UWORD8 *pu1_src;
    UWORD8 *pu1_dst;
    WORD32 wd;
    WORD32 ht;
    WORD32 src_strd;
    WORD32 dst_strd;
} deint_plane_t;

static WORD32 impeg2d_abs_dif(WORD32 a, WORD32 b)
{
    return (a > b) ? (a - b) : (b - a);
}

static UWORD8 impeg2d_avg(WORD32 a, WORD32 b)
{
    return (UWORD8)((a + b + 1) >> 1);
}

static WORD32 impeg2d_clamp_x(WORD32 x, WORD32 wd)
{
    if(x < 0)
        return 0;
    if(x >= wd)
        return wd - 1;
    return x;
}

/* SAD over an 8x4 field window. Field rows are separated by fld_strd. */
static WORD32 impeg2d_sad_8x4(UWORD8 *pu1_cur,
                               UWORD8 *pu1_prv,
                               WORD32 fld_strd)
{
    WORD32 sad = 0;
    WORD32 i, j;

    for(j = 0; j < (BLK_HT >> 1); j++)
    {
        for(i = 0; i < BLK_WD; i++)
            sad += impeg2d_abs_dif(pu1_cur[i], pu1_prv[i]);
        pu1_cur += fld_strd;
        pu1_prv += fld_strd;
    }
    return sad;
}

/* Variance over an 8x4 field window. */
static WORD32 impeg2d_variance_8x4(UWORD8 *pu1_src, WORD32 fld_strd)
{
    WORD32 sum = 0, sum_sqr = 0;
    WORD32 i, j;
    WORD32 blk_sz = BLK_WD * (BLK_HT >> 1);

    for(j = 0; j < (BLK_HT >> 1); j++)
    {
        for(i = 0; i < BLK_WD; i++)
        {
            sum += pu1_src[i];
            sum_sqr += pu1_src[i] * pu1_src[i];
        }
        pu1_src += fld_strd;
    }

    return ((sum_sqr * blk_sz) - (sum * sum)) / (blk_sz * blk_sz);
}

/* Combing artifact check over one 4x4 field half. */
static WORD32 impeg2d_cac_4x4(UWORD8 *pu1_first,
                              UWORD8 *pu1_other,
                              WORD32 fld_strd)
{
    WORD32 i, j;
    WORD32 adj = 0, alt = 0;
    UWORD8 *pu1_f, *pu1_o;

    /* Row based adjacent and alternate differences */
    pu1_f = pu1_first;
    pu1_o = pu1_other;
    for(j = 0; j < BLK_HT; j += 4)
    {
        WORD32 sf0 = 0, so0 = 0, sf1 = 0, so1 = 0;

        for(i = 0; i < SUB_BLK_WD; i++)
        {
            sf0 += pu1_f[i];
            so0 += pu1_o[i];
        }
        pu1_f += fld_strd;
        pu1_o += fld_strd;

        for(i = 0; i < SUB_BLK_WD; i++)
        {
            sf1 += pu1_f[i];
            so1 += pu1_o[i];
        }
        pu1_f += fld_strd;
        pu1_o += fld_strd;

        if(impeg2d_abs_dif(sf0, so0) >= RSUM_CSUM_THRESH)
            adj += impeg2d_abs_dif(sf0, so0);
        if(impeg2d_abs_dif(sf1, so1) >= RSUM_CSUM_THRESH)
            adj += impeg2d_abs_dif(sf1, so1);

        alt += impeg2d_abs_dif(sf0, sf1);
        alt += impeg2d_abs_dif(so0, so1);
    }

    /* Column based adjacent and alternate differences */
    {
        WORD32 diff_adj = 0, diff_alt = 0;
        UWORD8 *f0 = pu1_first;
        UWORD8 *f1 = pu1_first + fld_strd;
        UWORD8 *f2 = pu1_first + 2 * fld_strd;
        UWORD8 *f3 = pu1_first + 3 * fld_strd;
        UWORD8 *o0 = pu1_other;
        UWORD8 *o1 = pu1_other + fld_strd;
        UWORD8 *o2 = pu1_other + 2 * fld_strd;
        UWORD8 *o3 = pu1_other + 3 * fld_strd;

        for(i = 0; i < SUB_BLK_WD; i++)
        {
            WORD32 vf, vo;

            vf = impeg2d_avg(impeg2d_avg(f0[i], f1[i]),
                             impeg2d_avg(f2[i], f3[i]));
            vo = impeg2d_avg(impeg2d_avg(o0[i], o1[i]),
                             impeg2d_avg(o2[i], o3[i]));
            if(impeg2d_abs_dif(vf, vo) >= (RSUM_CSUM_THRESH >> 2))
                diff_adj += impeg2d_abs_dif(vf, vo);

            vf = impeg2d_avg(impeg2d_avg(f0[i], o0[i]),
                             impeg2d_avg(f2[i], o2[i]));
            vo = impeg2d_avg(impeg2d_avg(f1[i], o1[i]),
                             impeg2d_avg(f3[i], o3[i]));
            diff_alt += impeg2d_abs_dif(vf, vo);
        }
        adj += diff_adj << 2;
        alt += diff_alt << 2;
    }

    alt += (alt >> SAD_BIAS_MULT_SHIFT) + (SAD_BIAS_ADDITIVE >> 1);
    return (alt < adj);
}

/* Combing artifact check over an 8x8 block (two 4x4 field halves). */
static WORD32 impeg2d_cac_8x8(UWORD8 *pu1_first,
                              UWORD8 *pu1_other,
                              WORD32 fld_strd)
{
    WORD32 ca;

    ca = impeg2d_cac_4x4(pu1_first, pu1_other, fld_strd);
    if(ca)
        return ca;

    ca = impeg2d_cac_4x4(pu1_first + SUB_BLK_WD,
                         pu1_other + SUB_BLK_WD, fld_strd);
    return ca;
}

/*
 * Reconstruct the other field's rows of one block by spatial interpolation
 * from the picture's own first field. Only real first-field image rows are
 * read: candidate pixels are clamped to the image width and the missing
 * neighbour at the top/bottom image edge collapses to the one available
 * first-field row. No pixel is read from the other field or from padding.
 */
static void impeg2d_deint_spatial_block(deint_plane_t *ps_plane,
                                        WORD32 bx,
                                        WORD32 by,
                                        WORD32 bw,
                                        WORD32 bh,
                                        WORD32 other_parity)
{
    WORD32 r;
    WORD32 num_groups;

    num_groups = (bw + SUB_BLK_WD - 1) / SUB_BLK_WD;
    if(0 == num_groups)
        num_groups = 1;

    for(r = by; r < by + bh; r++)
    {
        WORD32 have_up, have_dn;
        UWORD8 *pu1_out;
        WORD32 g;

        if((r & 1) != other_parity)
            continue;

        have_up = (r >= 1);
        have_dn = (r + 1 < ps_plane->ht);
        pu1_out = ps_plane->pu1_dst + r * ps_plane->dst_strd;

        for(g = 0; g < num_groups; g++)
        {
            WORD32 gx0 = bx + g * SUB_BLK_WD;
            WORD32 gx1 = MIN(gx0 + SUB_BLK_WD, bx + bw);
            WORD32 k;
            WORD32 shift = 0;

            if(have_up && have_dn)
            {
                WORD32 adiff[3] = {0, 0, 0};
                UWORD8 *pu1_up = ps_plane->pu1_src + (r - 1) * ps_plane->src_strd;
                UWORD8 *pu1_dn = ps_plane->pu1_src + (r + 1) * ps_plane->src_strd;

                for(k = gx0; k < gx1; k++)
                {
                    WORD32 l = impeg2d_clamp_x(k - 1, ps_plane->wd);
                    WORD32 c = impeg2d_clamp_x(k, ps_plane->wd);
                    WORD32 rr = impeg2d_clamp_x(k + 1, ps_plane->wd);

                    adiff[0] += impeg2d_abs_dif(pu1_up[c], pu1_dn[c]);
                    adiff[1] += impeg2d_abs_dif(pu1_up[l], pu1_dn[rr]);
                    adiff[2] += impeg2d_abs_dif(pu1_up[rr], pu1_dn[l]);
                }

                adiff[0] *= EDGE_BIAS_0;
                adiff[1] *= EDGE_BIAS_1;
                adiff[2] *= EDGE_BIAS_1;

                if(adiff[2] <= adiff[1])
                {
                    if(adiff[2] <= adiff[0])
                        shift = 1;
                }
                else if(adiff[1] <= adiff[0])
                {
                    shift = -1;
                }

                for(k = gx0; k < gx1; k++)
                {
                    UWORD8 *pu1_up = ps_plane->pu1_src + (r - 1) * ps_plane->src_strd;
                    UWORD8 *pu1_dn = ps_plane->pu1_src + (r + 1) * ps_plane->src_strd;
                    WORD32 a = impeg2d_clamp_x(k + shift, ps_plane->wd);
                    WORD32 b = impeg2d_clamp_x(k - shift, ps_plane->wd);
                    pu1_out[k] = impeg2d_avg(pu1_up[a], pu1_dn[b]);
                }
            }
            else if(have_up)
            {
                UWORD8 *pu1_up = ps_plane->pu1_src + (r - 1) * ps_plane->src_strd;
                for(k = gx0; k < gx1; k++)
                    pu1_out[k] = pu1_up[impeg2d_clamp_x(k, ps_plane->wd)];
            }
            else if(have_dn)
            {
                UWORD8 *pu1_dn = ps_plane->pu1_src + (r + 1) * ps_plane->src_strd;
                for(k = gx0; k < gx1; k++)
                    pu1_out[k] = pu1_dn[impeg2d_clamp_x(k, ps_plane->wd)];
            }
        }
    }
}

/* Weave: keep the other field's own pixels for one block. */
static void impeg2d_deint_weave_block(deint_plane_t *ps_plane,
                                      WORD32 bx,
                                      WORD32 by,
                                      WORD32 bw,
                                      WORD32 bh,
                                      WORD32 other_parity)
{
    WORD32 r;

    for(r = by; r < by + bh; r++)
    {
        if((r & 1) != other_parity)
            continue;
        memcpy(ps_plane->pu1_dst + r * ps_plane->dst_strd + bx,
               ps_plane->pu1_src + r * ps_plane->src_strd + bx, bw);
    }
}

/*
 * Deinterlace one component.
 *
 * The picture's first display field occupies its physical rows verbatim
 * (even rows for a top field first, odd rows for a bottom field first).
 * The other field is either woven from its own pixels or rebuilt from the
 * first field, block by block, using the library's stationarity/combing
 * decisions. The weave reference is the same-parity field of the previous
 * displayed interlaced picture; without one, spatial filtering is used.
 */
static void impeg2d_deint_plane(dec_state_t *ps_dec,
                                deint_plane_t *ps_plane,
                                pic_buf_t *ps_src_pic,
                                WORD32 start_row,
                                WORD32 num_rows,
                                WORD32 is_chroma)
{
    WORD32 r0, rn;
    WORD32 first_parity, other_parity;
    WORD32 r, blk_x, blk_y;
    WORD32 num_blk_x, num_blk_y;
    UWORD8 *pu1_prv_base;
    WORD32 st_thresh, vrnc_avg;
    WORD32 fld_strd;

    r0 = is_chroma ? (start_row >> 1) : start_row;
    rn = is_chroma ? (num_rows >> 1) : num_rows;

    if(rn <= 0 || r0 >= ps_plane->ht)
        return;
    if(r0 + rn > ps_plane->ht)
        rn = ps_plane->ht - r0;

    /* top field first  -> first field on even rows (parity 0)
     * bottom field first -> first field on odd rows  (parity 1) */
    first_parity = ps_src_pic->u2_top_field_first ? 0 : 1;
    other_parity = first_parity ^ 1;
    fld_strd = ps_plane->src_strd << 1;

    st_thresh = is_chroma ? (ST_THRESH >> 1) : ST_THRESH;
    vrnc_avg = is_chroma ? VAR_AVG_CHROMA : VAR_AVG_LUMA;

    /* Step 1: the first display field passes through untouched. */
    for(r = r0; r < r0 + rn; r++)
    {
        if((r & 1) == first_parity)
        {
            memcpy(ps_plane->pu1_dst + r * ps_plane->dst_strd,
                   ps_plane->pu1_src + r * ps_plane->src_strd,
                   ps_plane->wd);
        }
    }

    /* Same-parity field of the previous displayed interlaced picture,
     * taken from display order history. NULL selects spatial fallback. */
    pu1_prv_base = NULL;
    if(ps_dec->ps_deint_prv_pic && ps_dec->ps_deint_prv_pic->pu1_y)
    {
        if(0 == is_chroma)
            pu1_prv_base = ps_dec->ps_deint_prv_pic->pu1_y;
        else if(1 == is_chroma)
            pu1_prv_base = ps_dec->ps_deint_prv_pic->pu1_u;
        else
            pu1_prv_base = ps_dec->ps_deint_prv_pic->pu1_v;
    }

    num_blk_x = (ps_plane->wd + BLK_WD - 1) / BLK_WD;
    num_blk_y = (ps_plane->ht + BLK_HT - 1) / BLK_HT;

    /* Step 2: decide weave vs spatial for every other-field block. */
    for(blk_y = 0; blk_y < num_blk_y; blk_y++)
    {
        WORD32 by = blk_y * BLK_HT;
        WORD32 bh = MIN(BLK_HT, ps_plane->ht - by);
        WORD32 ry0 = MAX(by, r0);
        WORD32 ry1 = MIN(by + bh, r0 + rn);

        if(ry0 >= ry1)
            continue;

        for(blk_x = 0; blk_x < num_blk_x; blk_x++)
        {
            WORD32 bx = blk_x * BLK_WD;
            WORD32 bw = MIN(BLK_WD, ps_plane->wd - bx);
            WORD32 full_blk = (BLK_WD == bw) && (BLK_HT == bh);
            WORD32 whole_in_range = (ry0 == by) && (ry1 == by + bh);
            WORD32 weave = 0;

            if(full_blk && whole_in_range && (NULL != pu1_prv_base))
            {
                UWORD8 *pu1_cur_other = ps_plane->pu1_src
                                + (by + other_parity) * ps_plane->src_strd + bx;
                UWORD8 *pu1_cur_first = ps_plane->pu1_src
                                + (by + first_parity) * ps_plane->src_strd + bx;
                UWORD8 *pu1_prv_other = pu1_prv_base
                                + (by + other_parity) * ps_plane->src_strd + bx;
                WORD32 sad, vrnc, cac;
                WORD32 th_num, th_den;

                sad = impeg2d_sad_8x4(pu1_cur_other, pu1_prv_other, fld_strd);
                vrnc = impeg2d_variance_8x4(pu1_cur_other, fld_strd);

                th_num = st_thresh;
                th_num *= vrnc_avg + ((MOD_IDX_ST_NUM * vrnc) >> MOD_IDX_ST_SHIFT);
                th_den = vrnc + ((MOD_IDX_ST_NUM * vrnc_avg) >> MOD_IDX_ST_SHIFT);

                cac = 0;
                if((sad * th_den) <= th_num)
                {
                    cac = impeg2d_cac_8x8(pu1_cur_first, pu1_cur_other, fld_strd);
                }

                weave = (0 == cac) && ((sad * th_den) <= th_num);
            }

            if(weave)
            {
                impeg2d_deint_weave_block(ps_plane, bx, ry0, bw, ry1 - ry0,
                                          other_parity);
            }
            else
            {
                impeg2d_deint_spatial_block(ps_plane, bx, ry0, bw, ry1 - ry0,
                                            other_parity);
            }
        }
    }
}

/******************************************************************************
*  Function Name   : impeg2d_deint_ctxt_size
*
*  Description     : Returns the deinterlacer context size (memory record ABI)
******************************************************************************/
WORD32 impeg2d_deint_ctxt_size(void)
{
    return ideint_ctxt_size();
}

/******************************************************************************
*  Function Name   : impeg2d_deinterlace
*
*  Description     : Deinterlace the picture currently being displayed. All
*                    decisions use the displayed picture's own flags, so I/P/B
*                    reordering cannot make a picture being parsed influence a
*                    different picture on the display output.
*
*  Arguments       :
*  dec             : Decoder Context
*  ps_src_pic      : Displayed picture
*  ps_disp_frm_buf : Display output buffer
*  start_row       : First luma frame row of this processing slice
*  num_rows        : Number of luma frame rows in this slice
*
*  Values Returned : 0 on success, -1 on error
******************************************************************************/
WORD32 impeg2d_deinterlace(dec_state_t *ps_dec,
                           pic_buf_t *ps_src_pic,
                           iv_yuv_buf_t *ps_disp_frm_buf,
                           WORD32 start_row,
                           WORD32 num_rows)
{
    deint_plane_t as_planes[3];
    UWORD8 *pu1_dst_y, *pu1_dst_u, *pu1_dst_v;
    UWORD8 *pu1_deint_y, *pu1_deint_u, *pu1_deint_v;
    WORD32 use_fmt_buf;
    WORD32 i;
    WORD32 frame_wd;

    if((NULL == ps_src_pic) || (NULL == ps_src_pic->pu1_y) || (0 == num_rows))
        return -1;

    frame_wd = ps_dec->u2_frame_width;

    pu1_dst_y = ps_disp_frm_buf->pv_y_buf;
    pu1_dst_u = ps_disp_frm_buf->pv_u_buf;
    pu1_dst_v = ps_disp_frm_buf->pv_v_buf;

    /* For non-420P outputs, deinterlace into the intermediate buffer first
     * and reuse the existing format conversion afterwards. */
    use_fmt_buf = (IV_YUV_420P != ps_dec->i4_chromaFormat);
    if(use_fmt_buf)
    {
        WORD32 wd = ALIGN16(ps_dec->u2_horizontal_size);
        WORD32 ht = ALIGN16(ps_dec->u2_vertical_size);

        pu1_deint_y = ps_dec->pu1_deint_fmt_buf;
        pu1_deint_u = pu1_deint_y + wd * ht;
        pu1_deint_v = pu1_deint_u + wd * ht / 4;
    }
    else
    {
        pu1_deint_y = pu1_dst_y;
        pu1_deint_u = pu1_dst_u;
        pu1_deint_v = pu1_dst_v;
    }

    as_planes[0].pu1_src = ps_src_pic->pu1_y;
    as_planes[0].pu1_dst = pu1_deint_y;
    as_planes[0].wd = ps_dec->u2_horizontal_size;
    as_planes[0].ht = ps_dec->u2_vertical_size;
    as_planes[0].src_strd = frame_wd;
    as_planes[0].dst_strd = ps_dec->u4_frm_buf_stride;

    for(i = 1; i < 3; i++)
    {
        as_planes[i].pu1_src = (1 == i) ? ps_src_pic->pu1_u : ps_src_pic->pu1_v;
        as_planes[i].pu1_dst = (1 == i) ? pu1_deint_u : pu1_deint_v;
        as_planes[i].wd = ps_dec->u2_horizontal_size >> 1;
        as_planes[i].ht = ps_dec->u2_vertical_size >> 1;
        as_planes[i].src_strd = frame_wd >> 1;
        as_planes[i].dst_strd = ps_dec->u4_frm_buf_stride >> 1;
    }

    for(i = 0; i < 3; i++)
    {
        impeg2d_deint_plane(ps_dec, &as_planes[i], ps_src_pic,
                            start_row, num_rows, i != 0);
    }

    if(use_fmt_buf)
    {
        pic_buf_t s_src_pic;

        s_src_pic = *ps_src_pic;
        s_src_pic.pu1_y = pu1_deint_y;
        s_src_pic.pu1_u = pu1_deint_u;
        s_src_pic.pu1_v = pu1_deint_v;

        impeg2d_format_convert(ps_dec,
                               &s_src_pic,
                               ps_disp_frm_buf,
                               start_row,
                               num_rows);
    }

    return 0;
}

/******************************************************************************
*  Function Name   : impeg2d_deint_note_displayed_pic
*
*  Description     : Track display-order history for the weave stationarity
*                    decision. Only an actually displayed interlaced picture
*                    becomes the previous field source; a progressive picture
*                    or a call without output clears the history so the
*                    existing no-previous-field fallback is used afterwards.
******************************************************************************/
void impeg2d_deint_note_displayed_pic(dec_state_t *ps_dec,
                                      pic_buf_t *ps_disp_pic)
{
    if(0 == ps_dec->u4_deinterlace)
        return;

    if(NULL == ps_disp_pic)
        return;

    if(ps_disp_pic->u2_progressive_frame)
    {
        ps_dec->ps_deint_prv_pic = NULL;
    }
    else
    {
        ps_dec->ps_deint_prv_pic = ps_disp_pic;
    }
}
