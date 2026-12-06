/*
 * Unit-level checks for the display deinterlacer.
 *
 * These tests call impeg2d_deinterlace() directly with hand-built decoder
 * state and picture buffers, so the weave/spatial decision is fully
 * deterministic (no encoder quantization involved). They cover what the
 * encoded smoke clips cannot: a block that passes the stationarity check and
 * is therefore woven from the previous displayed picture, for both field
 * orders, plus the no-previous-field spatial fallback and the image edges.
 *
 * Run through task_support/run.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iv_datatypedef.h"
#include "iv.h"
#include "ivd.h"
#include "ithread.h"
#include "impeg2_job_queue.h"
#include "impeg2_macros.h"
#include "impeg2_buf_mgr.h"
#include "impeg2_disp_mgr.h"
#include "impeg2_defs.h"
#include "impeg2_platform_macros.h"
#include "impeg2_inter_pred.h"
#include "impeg2_idct.h"
#include "impeg2_format_conv.h"
#include "impeg2d.h"
#include "impeg2d_bitstream.h"
#include "impeg2d_debug.h"
#include "impeg2d_structs.h"
#include "impeg2d_mc.h"
#include "impeg2d_pic_proc.h"
#include "impeg2d_deinterlace.h"

#define W 16
#define H 16
#define STRD 16
#define PLANE_Y (W * H)
#define PLANE_C (W * H / 4)

typedef struct
{
    UWORD8 y[PLANE_Y];
    UWORD8 u[PLANE_C];
    UWORD8 v[PLANE_C];
} raw_pic_t;

static UWORD8 avg8(UWORD32 a, UWORD32 b)
{
    return (UWORD8)((a + b + 1) >> 1);
}

static void fill_pic(raw_pic_t *p, UWORD8 first_val, UWORD8 other_val,
                     UWORD32 first_parity)
{
    UWORD32 r, c;
    for(r = 0; r < H; r++)
    {
        UWORD8 v = ((r & 1) == first_parity) ? first_val : other_val;
        for(c = 0; c < W; c++)
            p->y[r * STRD + c] = v;
    }
    for(r = 0; r < H / 2; r++)
    {
        UWORD8 v = ((r & 1) == first_parity) ? (UWORD8)(first_val / 2)
                                             : (UWORD8)(other_val / 2);
        for(c = 0; c < W / 2; c++)
        {
            p->u[r * (STRD / 2) + c] = v;
            p->v[r * (STRD / 2) + c] = v;
        }
    }
}

static WORD32 run_case(UWORD32 top_field_first, UWORD32 with_history)
{
    dec_state_t dec;
    pic_buf_t cur, prv;
    iv_yuv_buf_t dst;
    raw_pic_t cur_raw, prv_raw, out;
    UWORD32 first_parity = top_field_first ? 0 : 1;
    UWORD32 other_parity = first_parity ^ 1;
    UWORD32 r, c, failures = 0;
    /* First field 30 everywhere. For the weave case the other field is 31
     * (close enough to avoid a combing artifact, and distinct from the value
     * 30 that pure first-field interpolation would produce). For the spatial
     * case it is 90. */
    const UWORD8 first_val = 30;
    const UWORD8 cur_other = with_history ? 31 : 90;
    const UWORD8 kept_marker = 31;

    memset(&dec, 0, sizeof(dec));
    memset(&out, 0, sizeof(out));
    dec.i4_chromaFormat = IV_YUV_420P;
    dec.u2_horizontal_size = W;
    dec.u2_vertical_size = H;
    dec.u2_frame_width = STRD;
    dec.u4_frm_buf_stride = STRD;
    dec.u4_deinterlace = 1;
    dec.ps_deint_prv_pic = NULL;

    /* Current picture: first field value 30, other field value 90. */
    fill_pic(&cur_raw, first_val, cur_other, first_parity);
    cur.pu1_y = cur_raw.y;
    cur.pu1_u = cur_raw.u;
    cur.pu1_v = cur_raw.v;
    cur.i4_buf_id = 0;
    cur.u2_top_field_first = (UWORD16)top_field_first;
    cur.u2_progressive_frame = 0;

    prv.pu1_y = prv_raw.y;
    prv.pu1_u = prv_raw.u;
    prv.pu1_v = prv_raw.v;
    prv.i4_buf_id = 1;
    prv.u2_top_field_first = (UWORD16)top_field_first;
    prv.u2_progressive_frame = 0;

    dst.pv_y_buf = out.y;
    dst.pv_u_buf = out.u;
    dst.pv_v_buf = out.v;
    dst.u4_y_strd = STRD;
    dst.u4_u_strd = STRD / 2;
    dst.u4_v_strd = STRD / 2;

    if(with_history)
    {
        /* Previous displayed picture matches the current one on both fields,
         * so the same-parity SAD is zero (stationary) and there is no combing
         * artifact: the block must be woven, keeping the other field's own
         * 31 instead of interpolating 30 from the first field. */
        fill_pic(&prv_raw, first_val, kept_marker, first_parity);
        dec.ps_deint_prv_pic = &prv;
    }

    if(impeg2d_deinterlace(&dec, &cur, &dst, 0, H) != 0)
    {
        printf("  FAIL tff=%u history=%u: deinterlace returned error\n",
               top_field_first, with_history);
        return 1;
    }

    /* First display field rows must be the picture's own pixels. */
    for(r = 0; r < H; r++)
    {
        if((r & 1) != first_parity)
            continue;
        for(c = 0; c < W; c++)
        {
            if(out.y[r * STRD + c] != 30)
            {
                printf("  FAIL tff=%u history=%u: first field pixel (%u,%u) "
                       "changed to %u\n", top_field_first, with_history, r, c,
                       out.y[r * STRD + c]);
                failures++;
            }
        }
    }

    for(r = 0; r < H; r++)
    {
        if((r & 1) != other_parity)
            continue;
        for(c = 0; c < W; c++)
        {
            UWORD8 got = out.y[r * STRD + c];
            if(with_history)
            {
                /* Stationary block: other field is woven (kept) verbatim. */
                if(got != kept_marker)
                {
                    printf("  FAIL tff=%u history=%u: expected woven pixel "
                           "%u at (%u,%u), got %u\n", top_field_first,
                           with_history, kept_marker, r, c, got);
                    failures++;
                }
            }
            else
            {
                /* No history: spatial interpolation from first field only.
                 * Interior rows average two real first-field rows; edge
                 * rows copy the single available neighbour. */
                UWORD8 expected;
                if(r > 0 && r + 1 < H)
                    expected = avg8(30, 30);
                else
                    expected = 30;
                if(got != expected)
                {
                    printf("  FAIL tff=%u history=%u: expected spatial value "
                           "%u at edge/interior (%u,%u), got %u\n",
                           top_field_first, with_history, expected, r, c, got);
                    failures++;
                }
            }
        }
    }

    /* Chroma planes must obey the same first-field preservation rule. */
    for(r = 0; r < H / 2; r++)
    {
        if((r & 1) != first_parity)
            continue;
        for(c = 0; c < W / 2; c++)
        {
            if(out.u[r * (STRD / 2) + c] != 15
               || out.v[r * (STRD / 2) + c] != 15)
            {
                printf("  FAIL tff=%u history=%u: chroma first field changed\n",
                       top_field_first, with_history);
                failures++;
                break;
            }
        }
    }

    if(failures)
        return 1;
    printf("  PASS tff=%u history=%u (%s)\n", top_field_first, with_history,
           with_history ? "weave keeps previous same-parity field"
                        : "no-history spatial fallback and edges");
    return 0;
}

/* A progressive picture must clear the weave history. */
static WORD32 run_history_reset(void)
{
    dec_state_t dec;
    pic_buf_t prv, prog;
    raw_pic_t raw;

    memset(&dec, 0, sizeof(dec));
    dec.u4_deinterlace = 1;
    prv.u2_progressive_frame = 0;
    dec.ps_deint_prv_pic = &prv;

    prog.pu1_y = raw.y;
    prog.pu1_u = raw.u;
    prog.pu1_v = raw.v;
    prog.u2_progressive_frame = 1;
    impeg2d_deint_note_displayed_pic(&dec, &prog);
    if(dec.ps_deint_prv_pic != NULL)
    {
        printf("  FAIL history reset: progressive picture kept history\n");
        return 1;
    }

    dec.ps_deint_prv_pic = &prv;
    impeg2d_deint_note_displayed_pic(&dec, NULL);
    if(dec.ps_deint_prv_pic != &prv)
    {
        printf("  FAIL history reset: no-output call altered history\n");
        return 1;
    }
    printf("  PASS history reset on progressive picture and no-output call\n");
    return 0;
}

int main(void)
{
    WORD32 failures = 0;
    failures += run_case(1, 1);  /* top field first, woven */
    failures += run_case(0, 1);  /* bottom field first, woven */
    failures += run_case(1, 0);  /* top field first, spatial */
    failures += run_case(0, 0);  /* bottom field first, spatial */
    failures += run_history_reset();

    if(failures)
    {
        printf("DEINTERLACE UNIT FAILURES: %d\n", failures);
        return 1;
    }
    printf("ALL DEINTERLACE UNIT CHECKS PASSED\n");
    return 0;
}
