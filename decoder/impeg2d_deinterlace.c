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

/* Field parity inside a plane: top field occupies the even physical rows and
 * bottom field occupies the odd physical rows, for every component. */
#define DEINT_TOP_PARITY    0
#define DEINT_BOT_PARITY    1

/* Local pixel helpers; pulling in icv_macros.h here would clash with the
 * decoder's impeg2_macros.h SIGN definition. */
#define DEINT_ABS_DIF(x, y) (((x) > (y)) ? ((x) - (y)) : ((y) - (x)))
#define DEINT_AVG(a, b)     (((a) + (b) + 1) >> 1)

/* Stationarity test tuning, same constants as the library deinterlacer.
 * ST_THRESH is calibrated for an 8x4 field block (32 samples). */
#define DEINT_ST_THRESH_32  ((15 * 32) >> 1)
#define DEINT_MOD_NUM       3
#define DEINT_MOD_SHIFT     1
#define DEINT_VRNC_AVG_LUMA     735
#define DEINT_VRNC_AVG_CHROMA   38
#define DEINT_EDGE_BIAS_0   5
#define DEINT_EDGE_BIAS_1   7

typedef struct
{
    UWORD8 *pu1_src;
    UWORD8 *pu1_dst;
    UWORD8 *pu1_prev;
    WORD32 i4_wd;
    WORD32 i4_ht;
    WORD32 i4_src_strd;
    WORD32 i4_dst_strd;
    WORD32 i4_prev_strd;
    WORD32 i4_first_parity;
    WORD32 i4_vrnc_avg;
} deint_plane_t;

static WORD32 impeg2d_deint_clamp(WORD32 i4_x, WORD32 i4_max)
{
    if(i4_x < 0)
        return 0;
    if(i4_x >= i4_max)
        return i4_max - 1;
    return i4_x;
}

/* SAD between two same-parity field blocks over the valid block pixels only.
 * Row pointers advance by two plane rows (one field row). */
static WORD32 impeg2d_deint_sad(UWORD8 *pu1_a, UWORD8 *pu1_b,
                                 WORD32 i4_strd_a, WORD32 i4_strd_b,
                                 WORD32 i4_wd, WORD32 i4_field_rows)
{
    WORD32 sad = 0;
    WORD32 r, c;

    for(r = 0; r < i4_field_rows; r++)
    {
        for(c = 0; c < i4_wd; c++)
            sad += DEINT_ABS_DIF(pu1_a[c], pu1_b[c]);
        pu1_a += 2 * i4_strd_a;
        pu1_b += 2 * i4_strd_b;
    }
    return sad;
}

/* Variance of a first-field block over its valid block pixels. */
static WORD32 impeg2d_deint_variance(UWORD8 *pu1_src, WORD32 i4_strd,
                                      WORD32 i4_wd, WORD32 i4_field_rows)
{
    WORD32 sum = 0, sum_sq = 0, n = 0;
    WORD32 r, c;

    for(r = 0; r < i4_field_rows; r++)
    {
        for(c = 0; c < i4_wd; c++)
        {
            WORD32 val = pu1_src[c];
            sum += val;
            sum_sq += val * val;
            n++;
        }
        pu1_src += 2 * i4_strd;
    }

    if(0 == n)
        return 0;

    return (n * sum_sq - sum * sum) / (n * n);
}

/* Spatial reconstruction of one second-field row from the first field only.
 * Candidates are the two first-field rows physically adjacent to the
 * destination row; when an adjacent row does not exist (picture edge) the
 * single available row is reused. Columns are clamped to real image columns,
 * so neither the other field nor any row-end padding is ever read. */
static void impeg2d_deint_spatial_row(deint_plane_t *ps_plane,
                                       WORD32 i4_dst_row,
                                       WORD32 i4_col_start,
                                       WORD32 i4_wd)
{
    WORD32 lo_row = i4_dst_row - 1;
    WORD32 hi_row = i4_dst_row + 1;
    WORD32 have_lo = (lo_row >= 0);
    WORD32 have_hi = (hi_row < ps_plane->i4_ht);
    UWORD8 *pu1_lo = NULL, *pu1_hi = NULL;
    UWORD8 *pu1_dst;
    WORD32 c;
    WORD32 shift = 0;

    if(have_lo)
        pu1_lo = ps_plane->pu1_src + lo_row * ps_plane->i4_src_strd;
    if(have_hi)
        pu1_hi = ps_plane->pu1_src + hi_row * ps_plane->i4_src_strd;

    /* Direction can only be chosen when both neighbouring first-field rows
     * exist. At the picture edge the output follows the single real row. */
    if(have_lo && have_hi)
    {
        WORD32 adiff[3] = {0, 0, 0};
        WORD32 dir_45_le_90, dir_45_le_135, dir_135_le_90;

        for(c = i4_col_start; c < i4_col_start + i4_wd; c++)
        {
            WORD32 cm1 = impeg2d_deint_clamp(c - 1, ps_plane->i4_wd);
            WORD32 cp1 = impeg2d_deint_clamp(c + 1, ps_plane->i4_wd);

            adiff[0] += DEINT_ABS_DIF(pu1_lo[c], pu1_hi[c]);
            adiff[1] += DEINT_ABS_DIF(pu1_lo[cm1], pu1_hi[cp1]);
            adiff[2] += DEINT_ABS_DIF(pu1_lo[cp1], pu1_hi[cm1]);
        }
        adiff[0] *= DEINT_EDGE_BIAS_0;
        adiff[1] *= DEINT_EDGE_BIAS_1;
        adiff[2] *= DEINT_EDGE_BIAS_1;

        dir_45_le_90  = (adiff[2] <= adiff[0]);
        dir_45_le_135 = (adiff[2] <= adiff[1]);
        dir_135_le_90 = (adiff[1] <= adiff[0]);

        if(1 == dir_45_le_135)
        {
            if(1 == dir_45_le_90)
                shift = 1;
        }
        else
        {
            if(1 == dir_135_le_90)
                shift = -1;
        }
    }

    pu1_dst = ps_plane->pu1_dst + i4_dst_row * ps_plane->i4_dst_strd;
    for(c = i4_col_start; c < i4_col_start + i4_wd; c++)
    {
        if(have_lo && have_hi)
        {
            WORD32 lo_c = impeg2d_deint_clamp(c + shift, ps_plane->i4_wd);
            WORD32 hi_c = impeg2d_deint_clamp(c - shift, ps_plane->i4_wd);
            pu1_dst[c] = (UWORD8)DEINT_AVG(pu1_lo[lo_c], pu1_hi[hi_c]);
        }
        else if(have_lo)
        {
            pu1_dst[c] = pu1_lo[c];
        }
        else
        {
            pu1_dst[c] = pu1_hi[c];
        }
    }
}

/* Reconstruct the second field of one plane for the rows inside [row_start,
 * row_end). The first field is always kept byte-for-byte. Each 8x8 block of
 * the second field is either weaved (kept as coded) when it matches the
 * same-parity field of the previous displayed interlaced picture, or
 * reconstructed spatially from the first field. */
static void impeg2d_deint_plane(deint_plane_t *ps_plane,
                                 WORD32 i4_row_start,
                                 WORD32 i4_row_end)
{
    WORD32 second_parity = 1 - ps_plane->i4_first_parity;
    WORD32 num_blk_x = (ps_plane->i4_wd + 7) >> 3;
    WORD32 num_blk_y = (ps_plane->i4_ht + 7) >> 3;
    WORD32 bx, by;

    /* Pass the first field through unchanged for the requested range. */
    {
        WORD32 r;
        for(r = i4_row_start; r < i4_row_end; r++)
        {
            if((r & 1) != ps_plane->i4_first_parity)
                continue;
            memcpy(ps_plane->pu1_dst + r * ps_plane->i4_dst_strd,
                   ps_plane->pu1_src + r * ps_plane->i4_src_strd,
                   ps_plane->i4_wd);
        }
    }

    for(by = 0; by < num_blk_y; by++)
    {
        WORD32 blk_row_base = (by << 3) + second_parity;
        WORD32 blk_row_end = MIN((by << 3) + 8, ps_plane->i4_ht);

        /* Second-field rows of this block that lie in the requested strip. */
        WORD32 rows[4];
        WORD32 num_rows = 0, k;

        for(k = 0; k < 4; k++)
        {
            WORD32 sr = blk_row_base + 2 * k;
            if(sr >= blk_row_end)
                break;
            if(sr >= i4_row_start && sr < i4_row_end)
                rows[num_rows++] = sr;
        }

        if(0 == num_rows)
            continue;

        for(bx = 0; bx < num_blk_x; bx++)
        {
            WORD32 col_start = bx << 3;
            WORD32 blk_wd = MIN(8, ps_plane->i4_wd - col_start);
            WORD32 field_rows_in_blk = (blk_row_end - blk_row_base + 1) >> 1;
            WORD32 n_pel = blk_wd * field_rows_in_blk;
            WORD32 weave = 0;

            if(NULL != ps_plane->pu1_prev)
            {
                UWORD8 *pu1_cur = ps_plane->pu1_src
                                + blk_row_base * ps_plane->i4_src_strd
                                + col_start;
                UWORD8 *pu1_prv = ps_plane->pu1_prev
                                + blk_row_base * ps_plane->i4_prev_strd
                                + col_start;
                UWORD8 *pu1_first = ps_plane->pu1_src
                                + ((by << 3) + ps_plane->i4_first_parity)
                                                * ps_plane->i4_src_strd
                                + col_start;
                WORD32 sad, vrnc, th_num, th_den, st_thresh;

                sad = impeg2d_deint_sad(pu1_prv, pu1_cur,
                                        ps_plane->i4_prev_strd,
                                        ps_plane->i4_src_strd,
                                        blk_wd, field_rows_in_blk);
                vrnc = impeg2d_deint_variance(pu1_first,
                                               ps_plane->i4_src_strd,
                                               blk_wd, field_rows_in_blk);

                st_thresh = (DEINT_ST_THRESH_32 * n_pel) / 32;
                th_num = st_thresh;
                th_num *= ps_plane->i4_vrnc_avg
                          + ((DEINT_MOD_NUM * vrnc) >> DEINT_MOD_SHIFT);
                th_den = vrnc
                         + ((DEINT_MOD_NUM * ps_plane->i4_vrnc_avg)
                            >> DEINT_MOD_SHIFT);

                weave = ((WORD32)sad * th_den <= th_num);
            }

            for(k = 0; k < num_rows; k++)
            {
                WORD32 sr = rows[k];
                if(weave)
                {
                    /* Static content: keep the coded second-field row. */
                    memcpy(ps_plane->pu1_dst + sr * ps_plane->i4_dst_strd
                           + col_start,
                           ps_plane->pu1_src + sr * ps_plane->i4_src_strd
                           + col_start,
                           blk_wd);
                }
                else
                {
                    impeg2d_deint_spatial_row(ps_plane, sr,
                                              col_start, blk_wd);
                }
            }
        }
    }
}

/* Previous displayed interlaced picture, or NULL when the no-previous-field
 * fallback has to be used (start, reset, or a progressive picture in between). */
static pic_buf_t *impeg2d_deint_get_prev_pic(dec_state_t *ps_dec)
{
    if(0 == ps_dec->u4_deint_prev_valid)
        return NULL;
    if(ps_dec->u2_deint_prev_progressive)
        return NULL;
    return ps_dec->ps_deint_prev_pic;
}

WORD32 impeg2d_deint_ctxt_size(void)
{
    /* The historical ideint context size is retained so that application
     * memory record layouts do not change. */
    return sizeof(WORD32);
}

/******************************************************************************
*  Function Name   : impeg2d_deinterlace
*
*  Description     : Deinterlace the picture currently being displayed. All
*                    decisions use the flags stored on the displayed picture
*                    buffer, so I/P/B reordering cannot mix them up with the
*                    picture being parsed.
******************************************************************************/
WORD32 impeg2d_deinterlace(dec_state_t *ps_dec,
                           pic_buf_t *ps_src_pic,
                           iv_yuv_buf_t *ps_disp_frm_buf,
                           WORD32 start_row,
                           WORD32 num_rows)
{
    UWORD8 *pu1_dst_y, *pu1_dst_u, *pu1_dst_v;
    UWORD8 *pu1_prev_y = NULL, *pu1_prev_u = NULL, *pu1_prev_v = NULL;
    pic_buf_t *ps_prev_pic;
    WORD32 i4_top_first;
    WORD32 i4_row_end;
    WORD32 comp;
    WORD32 i4_need_fmt_conv;

    if((NULL == ps_src_pic) || (NULL == ps_src_pic->pu1_y) || (0 == num_rows))
        return -1;

    /* Progressive pictures pass through untouched. */
    if(ps_src_pic->u2_progressive_frame)
    {
        impeg2d_format_convert(ps_dec, ps_src_pic, ps_disp_frm_buf,
                               start_row, num_rows);
        return 0;
    }

    /* Follow the picture that is actually on display, not the one under
     * decode in coding order. */
    i4_top_first = ps_src_pic->u2_top_field_first;

    ps_prev_pic = impeg2d_deint_get_prev_pic(ps_dec);
    if(ps_prev_pic)
    {
        pu1_prev_y = ps_prev_pic->pu1_y;
        pu1_prev_u = ps_prev_pic->pu1_u;
        pu1_prev_v = ps_prev_pic->pu1_v;
    }

    pu1_dst_y = ps_disp_frm_buf->pv_y_buf;
    pu1_dst_u = ps_disp_frm_buf->pv_u_buf;
    pu1_dst_v = ps_disp_frm_buf->pv_v_buf;

    i4_need_fmt_conv = (IV_YUV_420P != ps_dec->i4_chromaFormat);
    if(i4_need_fmt_conv)
    {
        WORD32 wd = ALIGN16(ps_dec->u2_horizontal_size);
        WORD32 ht = ALIGN16(ps_dec->u2_vertical_size);
        UWORD8 *pu1_buf_y = ps_dec->pu1_deint_fmt_buf;
        UWORD8 *pu1_buf_u = pu1_buf_y + wd * ht;
        UWORD8 *pu1_buf_v = pu1_buf_u + wd * ht / 4;

        pu1_dst_y = pu1_buf_y;
        pu1_dst_u = pu1_buf_u;
        pu1_dst_v = pu1_buf_v;
    }

    i4_row_end = MIN(start_row + num_rows, ps_dec->u2_vertical_size);

    for(comp = 0; comp < 3; comp++)
    {
        deint_plane_t s_plane;
        WORD32 i4_plane_start, i4_plane_end;

        if(0 == comp)
        {
            s_plane.pu1_src = ps_src_pic->pu1_y;
            s_plane.pu1_dst = pu1_dst_y;
            s_plane.pu1_prev = pu1_prev_y;
            s_plane.i4_wd = ps_dec->u2_horizontal_size;
            s_plane.i4_ht = ps_dec->u2_vertical_size;
            s_plane.i4_src_strd = ps_dec->u2_frame_width;
            s_plane.i4_dst_strd = ps_dec->u4_frm_buf_stride;
            s_plane.i4_prev_strd = ps_dec->u2_frame_width;
            s_plane.i4_vrnc_avg = DEINT_VRNC_AVG_LUMA;
            i4_plane_start = start_row;
            i4_plane_end = i4_row_end;
        }
        else
        {
            s_plane.pu1_src = (1 == comp) ? ps_src_pic->pu1_u
                                          : ps_src_pic->pu1_v;
            s_plane.pu1_dst = (1 == comp) ? pu1_dst_u : pu1_dst_v;
            s_plane.pu1_prev = (1 == comp) ? pu1_prev_u : pu1_prev_v;
            s_plane.i4_wd = ps_dec->u2_horizontal_size >> 1;
            s_plane.i4_ht = ps_dec->u2_vertical_size >> 1;
            s_plane.i4_src_strd = ps_dec->u2_frame_width >> 1;
            s_plane.i4_dst_strd = ps_dec->u4_frm_buf_stride >> 1;
            s_plane.i4_prev_strd = ps_dec->u2_frame_width >> 1;
            s_plane.i4_vrnc_avg = DEINT_VRNC_AVG_CHROMA;
            i4_plane_start = start_row >> 1;
            i4_plane_end = i4_row_end >> 1;
        }

        /* First displayed field keeps its physical position: top field is
         * the even rows, bottom field the odd rows. */
        s_plane.i4_first_parity = i4_top_first ? DEINT_TOP_PARITY
                                               : DEINT_BOT_PARITY;

        impeg2d_deint_plane(&s_plane, i4_plane_start, i4_plane_end);
    }

    /* Format convert the deinterlaced output when the app asks for a format
     * other than YUV420P, reusing the existing format conversion path. */
    if(i4_need_fmt_conv)
    {
        pic_buf_t s_deint_pic;

        s_deint_pic = *ps_src_pic;
        s_deint_pic.pu1_y = pu1_dst_y;
        s_deint_pic.pu1_u = pu1_dst_u;
        s_deint_pic.pu1_v = pu1_dst_v;

        impeg2d_format_convert(ps_dec, &s_deint_pic, ps_disp_frm_buf,
                               start_row, num_rows);
    }

    return 0;
}

/* Bookkeeping after a picture has been delivered. Keeps the existing display
 * buffer borrow/release rule (MPEG2_BUF_MGR_DEINT) and tracks the properties
 * of the last picture in actual display order for the weave decision. */
void impeg2d_deint_note_display(dec_state_t *ps_dec, pic_buf_t *ps_disp_pic)
{
    if(ps_dec->ps_deint_pic)
    {
        impeg2_buf_mgr_release(ps_dec->pv_pic_buf_mg,
                               ps_dec->ps_deint_pic->i4_buf_id,
                               MPEG2_BUF_MGR_DEINT);
    }

    ps_dec->ps_deint_pic = ps_disp_pic;

    ps_dec->ps_deint_prev_pic = ps_disp_pic;
    ps_dec->u4_deint_prev_valid = (NULL != ps_disp_pic);
    if(ps_disp_pic)
    {
        ps_dec->u2_deint_prev_progressive = ps_disp_pic->u2_progressive_frame;
    }
    else
    {
        ps_dec->u2_deint_prev_progressive = 0;
    }
}

void impeg2d_deint_reset(dec_state_t *ps_dec)
{
    ps_dec->ps_deint_pic = NULL;
    ps_dec->ps_deint_prev_pic = NULL;
    ps_dec->u4_deint_prev_valid = 0;
    ps_dec->u2_deint_prev_progressive = 0;
}
