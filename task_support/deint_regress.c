/*
 * Deinterlacing regression test for the Ittiam MPEG-2 decoder.
 *
 * It drives the real decoder API (create -> header -> frame decode -> flush)
 * on small 64x48 YUV420 elementary streams that contain I/P/B reordering, and
 * checks the display output produced with deinterlacing enabled against the
 * same input decoded with deinterlacing disabled:
 *
 *   - progressive pictures pass through byte for byte;
 *   - for interlaced pictures the picture's first display field keeps its
 *     physical rows (even rows when top field is first, odd rows when bottom
 *     field is first) byte for byte on Y, Cb and Cr;
 *   - the other field is rebuilt by spatial interpolation from first-field
 *     rows only, including the top and bottom image edges where only one
 *     neighbour exists; a minimum number of pixels must actually change so a
 *     whole-frame passthrough cannot satisfy the test;
 *   - every picture, including the last ones, is delivered either through a
 *     normal decode call or through the drain/flush calls, in display order;
 *   - single core and multi core slice paths produce identical output.
 *
 * Run through task_support/run.sh. No external decoder or media download is
 * used; the streams live next to this file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iv_datatypedef.h"
#include "iv.h"
#include "ivd.h"
#include "impeg2d.h"

#define WIDTH 64
#define HEIGHT 48
#define FRAME_BYTES (WIDTH * HEIGHT * 3 / 2)
#define NUM_PICTURES 8
#define MAX_CORES 2

typedef enum
{
    PIC_PROGRESSIVE = 0,
    PIC_INTERLACED_TFF,   /* first display field on even physical rows */
    PIC_INTERLACED_BFF,   /* first display field on odd physical rows  */
} pic_kind_t;

typedef struct
{
    const char *name;
    pic_kind_t expect[NUM_PICTURES]; /* display order, including drained frames */
} fixture_t;

static const fixture_t fixtures[] =
{
    /* All interlaced, top field first: even rows must be preserved. */
    {"tff",
     {PIC_INTERLACED_TFF, PIC_INTERLACED_TFF, PIC_INTERLACED_TFF,
      PIC_INTERLACED_TFF, PIC_INTERLACED_TFF, PIC_INTERLACED_TFF,
      PIC_INTERLACED_TFF, PIC_INTERLACED_TFF}},
    /* All interlaced, bottom field first: odd rows must be preserved. */
    {"bff",
     {PIC_INTERLACED_BFF, PIC_INTERLACED_BFF, PIC_INTERLACED_BFF,
      PIC_INTERLACED_BFF, PIC_INTERLACED_BFF, PIC_INTERLACED_BFF,
      PIC_INTERLACED_BFF, PIC_INTERLACED_BFF}},
    /* Mixed run in display order: start with no history, progressive pictures
     * break the interlaced run, the last progressive and interlaced pictures
     * arrive while draining. */
    {"mixed",
     {PIC_INTERLACED_BFF, PIC_PROGRESSIVE, PIC_INTERLACED_BFF,
      PIC_PROGRESSIVE, PIC_INTERLACED_BFF, PIC_INTERLACED_BFF,
      PIC_PROGRESSIVE, PIC_INTERLACED_BFF}},
    /* Fully progressive clip: every frame is untouched. */
    {"progressive",
     {PIC_PROGRESSIVE, PIC_PROGRESSIVE, PIC_PROGRESSIVE, PIC_PROGRESSIVE,
      PIC_PROGRESSIVE, PIC_PROGRESSIVE, PIC_PROGRESSIVE, PIC_PROGRESSIVE}},
};
#define NUM_FIXTURES ((WORD32)(sizeof(fixtures) / sizeof(fixtures[0])))

typedef struct
{
    UWORD8 planes[3][FRAME_BYTES]; /* tightly packed captured frames */
    UWORD32 flushed;               /* delivered after the flush control call */
} captured_frame_t;

typedef struct
{
    captured_frame_t frames[NUM_PICTURES];
    WORD32 count;
    WORD32 flush_count;
} capture_t;

static void *aligned_alloc_block(UWORD32 alignment, UWORD32 size)
{
    void *ptr = NULL;
    if(posix_memalign(&ptr, alignment, size) != 0)
        return NULL;
    return ptr;
}

/* One fully configured decoder instance. */
typedef struct
{
    iv_obj_t *handle;
    iv_mem_rec_t *mem_recs;
    UWORD32 num_mem_recs;
    UWORD8 *out_buf;
    UWORD32 out_size[3];
} decoder_t;

static IV_API_CALL_STATUS_T call_api(decoder_t *dec, void *ip, void *op)
{
    return impeg2d_api_function(dec->handle, ip, op);
}

static WORD32 decoder_create(decoder_t *dec,
                             UWORD32 deinterlace,
                             UWORD32 num_cores)
{
    impeg2d_num_mem_rec_ip_t num_ip;
    impeg2d_num_mem_rec_op_t num_op;
    impeg2d_fill_mem_rec_ip_t fill_ip;
    impeg2d_fill_mem_rec_op_t fill_op;
    impeg2d_init_ip_t init_ip;
    impeg2d_init_op_t init_op;
    impeg2d_ctl_set_num_cores_ip_t cores_ip;
    impeg2d_ctl_set_num_cores_op_t cores_op;
    UWORD32 i;

    memset(dec, 0, sizeof(*dec));
    memset(&num_ip, 0, sizeof(num_ip));
    memset(&num_op, 0, sizeof(num_op));
    num_ip.s_ivd_num_mem_rec_ip_t.u4_size = sizeof(num_ip);
    num_ip.s_ivd_num_mem_rec_ip_t.e_cmd = IV_CMD_GET_NUM_MEM_REC;
    num_op.s_ivd_num_mem_rec_op_t.u4_size = sizeof(num_op);
    IV_API_CALL_STATUS_T st;
    st = impeg2d_api_function(NULL, &num_ip, &num_op);
    if(st != IV_SUCCESS)
    {
        fprintf(stderr, "dbg num_mem_rec failed st=%d err=%u\n", (int)st,
                num_op.s_ivd_num_mem_rec_op_t.u4_error_code);
        return -1;
    }
    dec->num_mem_recs = num_op.s_ivd_num_mem_rec_op_t.u4_num_mem_rec;
    dec->mem_recs = calloc(dec->num_mem_recs, sizeof(iv_mem_rec_t));
    if(NULL == dec->mem_recs)
        return -1;
    for(i = 0; i < dec->num_mem_recs; i++)
        dec->mem_recs[i].u4_size = sizeof(iv_mem_rec_t);

    memset(&fill_ip, 0, sizeof(fill_ip));
    memset(&fill_op, 0, sizeof(fill_op));
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_size = sizeof(fill_ip);
    fill_ip.s_ivd_fill_mem_rec_ip_t.e_cmd = IV_CMD_FILL_NUM_MEM_REC;
    fill_ip.s_ivd_fill_mem_rec_ip_t.pv_mem_rec_location = dec->mem_recs;
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_max_frm_wd = WIDTH;
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_max_frm_ht = HEIGHT;
    fill_ip.u4_share_disp_buf = 0;
    fill_ip.u4_deinterlace = deinterlace;
    fill_ip.e_output_format = IV_YUV_420P;
    fill_op.s_ivd_fill_mem_rec_op_t.u4_size = sizeof(fill_op);
    if(impeg2d_api_function(NULL, &fill_ip, &fill_op) != IV_SUCCESS)
    {
        fprintf(stderr, "dbg fill failed err=%u\n",
                fill_op.s_ivd_fill_mem_rec_op_t.u4_error_code);
        return -1;
    }

    for(i = 0; i < dec->num_mem_recs; i++)
    {
        dec->mem_recs[i].pv_base = aligned_alloc_block(
                        dec->mem_recs[i].u4_mem_alignment,
                        dec->mem_recs[i].u4_mem_size);
        if(NULL == dec->mem_recs[i].pv_base)
            return -1;
    }

    memset(&init_ip, 0, sizeof(init_ip));
    memset(&init_op, 0, sizeof(init_op));
    init_ip.s_ivd_init_ip_t.u4_size = sizeof(init_ip);
    init_ip.s_ivd_init_ip_t.e_cmd = (IVD_API_COMMAND_TYPE_T)IV_CMD_INIT;
    init_op.s_ivd_init_op_t.u4_size = sizeof(init_op);
    init_ip.s_ivd_init_ip_t.u4_frm_max_wd = WIDTH;
    init_ip.s_ivd_init_ip_t.u4_frm_max_ht = HEIGHT;
    init_ip.s_ivd_init_ip_t.u4_num_mem_rec = dec->num_mem_recs;
    init_ip.s_ivd_init_ip_t.pv_mem_rec_location = dec->mem_recs;
    init_ip.s_ivd_init_ip_t.e_output_format = IV_YUV_420P;
    init_ip.u4_share_disp_buf = 0;
    init_ip.u4_deinterlace = deinterlace;
    init_ip.u4_keep_threads_active = 1;

    dec->handle = (iv_obj_t *)dec->mem_recs[0].pv_base;
    dec->handle->pv_fxns = &impeg2d_api_function;
    dec->handle->u4_size = sizeof(iv_obj_t);

    if(call_api(dec, &init_ip, &init_op) != IV_SUCCESS)
    {
        fprintf(stderr, "dbg init failed err=%u\n",
                init_op.s_ivd_init_op_t.u4_error_code);
        return -1;
    }

    memset(&cores_ip, 0, sizeof(cores_ip));
    memset(&cores_op, 0, sizeof(cores_op));
    cores_ip.u4_size = sizeof(cores_ip);
    cores_ip.e_cmd = IVD_CMD_VIDEO_CTL;
    cores_ip.e_sub_cmd =
        (IVD_CONTROL_API_COMMAND_TYPE_T)IMPEG2D_CMD_CTL_SET_NUM_CORES;
    cores_ip.u4_num_cores = num_cores;
    cores_op.u4_size = sizeof(cores_op);
    if(call_api(dec, &cores_ip, &cores_op) != IV_SUCCESS)
        return -1;

    return 0;
}

static WORD32 decoder_set_mode(decoder_t *dec, IVD_VIDEO_DECODE_MODE_T mode)
{
    ivd_ctl_set_config_ip_t ip;
    ivd_ctl_set_config_op_t op;

    memset(&ip, 0, sizeof(ip));
    memset(&op, 0, sizeof(op));
    ip.u4_size = sizeof(ip);
    ip.e_cmd = IVD_CMD_VIDEO_CTL;
    ip.e_sub_cmd = IVD_CMD_CTL_SETPARAMS;
    ip.e_vid_dec_mode = mode;
    ip.e_frm_skip_mode = IVD_SKIP_NONE;
    ip.e_frm_out_mode = IVD_DISPLAY_FRAME_OUT;
    ip.u4_disp_wd = 0;
    op.u4_size = sizeof(op);
    return call_api(dec, &ip, &op) == IV_SUCCESS ? 0 : -1;
}

static WORD32 decoder_query_buffers(decoder_t *dec)
{
    ivd_ctl_getbufinfo_ip_t ip;
    ivd_ctl_getbufinfo_op_t op;
    UWORD32 total, i;

    memset(&ip, 0, sizeof(ip));
    memset(&op, 0, sizeof(op));
    ip.u4_size = sizeof(ip);
    ip.e_cmd = IVD_CMD_VIDEO_CTL;
    ip.e_sub_cmd = IVD_CMD_CTL_GETBUFINFO;
    op.u4_size = sizeof(op);
    if(call_api(dec, &ip, &op) != IV_SUCCESS)
        return -1;

    total = 0;
    for(i = 0; i < op.u4_min_num_out_bufs; i++)
    {
        dec->out_size[i] = op.u4_min_out_buf_size[i];
        total += dec->out_size[i];
    }
    dec->out_buf = aligned_alloc_block(128, total);
    return NULL == dec->out_buf ? -1 : 0;
}

static void capture_frame(ivd_video_decode_op_t *op,
                          capture_t *cap,
                          UWORD32 flushed)
{
    iv_yuv_buf_t *frm;
    UWORD8 *dst;
    UWORD32 plane, r;
    static const UWORD32 plane_wd[3] = {WIDTH, WIDTH / 2, WIDTH / 2};
    static const UWORD32 plane_ht[3] = {HEIGHT, HEIGHT / 2, HEIGHT / 2};

    if(cap->count >= NUM_PICTURES)
        return;

    frm = &op->s_disp_frm_buf;
    dst = cap->frames[cap->count].planes[0];
    {
        UWORD8 *src = (UWORD8 *)frm->pv_y_buf;
        for(r = 0; r < plane_ht[0]; r++)
        {
            memcpy(dst, src, plane_wd[0]);
            dst += plane_wd[0];
            src += frm->u4_y_strd;
        }
    }
    for(plane = 1; plane < 3; plane++)
    {
        UWORD8 *src = (plane == 1) ? (UWORD8 *)frm->pv_u_buf
                                   : (UWORD8 *)frm->pv_v_buf;
        UWORD32 strd = (plane == 1) ? frm->u4_u_strd : frm->u4_v_strd;
        dst = cap->frames[cap->count].planes[plane];
        for(r = 0; r < plane_ht[plane]; r++)
        {
            memcpy(dst, src, plane_wd[plane]);
            dst += plane_wd[plane];
            src += strd;
        }
    }
    cap->frames[cap->count].flushed = flushed;
    cap->count++;
    if(flushed)
        cap->flush_count++;
}

/* Feed the whole stream, then flush the remaining display pictures. */
static WORD32 decoder_run(decoder_t *dec,
                          const UWORD8 *bitstream,
                          UWORD32 size,
                          capture_t *cap)
{
    ivd_video_decode_ip_t ip;
    ivd_video_decode_op_t op;
    ivd_ctl_flush_ip_t flush_ip;
    ivd_ctl_flush_op_t flush_op;
    UWORD32 offset = 0;

    memset(cap, 0, sizeof(*cap));
    if(decoder_set_mode(dec, IVD_DECODE_HEADER) != 0)
        return -1;

    memset(&ip, 0, sizeof(ip));
    memset(&op, 0, sizeof(op));
    ip.u4_size = sizeof(impeg2d_video_decode_ip_t);
    ip.e_cmd = IVD_CMD_VIDEO_DECODE;
    ip.pv_stream_buffer = (void *)bitstream;
    ip.u4_num_Bytes = size;
    op.u4_size = sizeof(impeg2d_video_decode_op_t);
    if(call_api(dec, &ip, &op) != IV_SUCCESS)
        return -1;
    offset = op.u4_num_bytes_consumed;

    /* After the header the real output buffer sizes are known. */
    if(decoder_query_buffers(dec) != 0)
        return -1;
    if(decoder_set_mode(dec, IVD_DECODE_FRAME) != 0)
        return -1;

    ip.s_out_buffer.u4_num_bufs = 3;
    ip.s_out_buffer.u4_min_out_buf_size[0] = dec->out_size[0];
    ip.s_out_buffer.u4_min_out_buf_size[1] = dec->out_size[1];
    ip.s_out_buffer.u4_min_out_buf_size[2] = dec->out_size[2];
    ip.s_out_buffer.pu1_bufs[0] = dec->out_buf;
    ip.s_out_buffer.pu1_bufs[1] = dec->out_buf + dec->out_size[0];
    ip.s_out_buffer.pu1_bufs[2] = dec->out_buf + dec->out_size[0]
                                   + dec->out_size[1];

    while(offset < size)
    {
        memset(&op, 0, sizeof(op));
        op.u4_size = sizeof(impeg2d_video_decode_op_t);
        ip.pv_stream_buffer = (void *)(bitstream + offset);
        ip.u4_num_Bytes = size - offset;
        if(call_api(dec, &ip, &op) != IV_SUCCESS)
            break;
        offset += op.u4_num_bytes_consumed;
        if(op.u4_output_present)
            capture_frame(&op, cap, 0);
    }

    /* Drain: same rule must apply to the last display pictures. */
    memset(&flush_ip, 0, sizeof(flush_ip));
    memset(&flush_op, 0, sizeof(flush_op));
    flush_ip.u4_size = sizeof(flush_ip);
    flush_ip.e_cmd = IVD_CMD_VIDEO_CTL;
    flush_ip.e_sub_cmd = IVD_CMD_CTL_FLUSH;
    flush_op.u4_size = sizeof(flush_op);
    if(call_api(dec, &flush_ip, &flush_op) != IV_SUCCESS)
        return -1;

    do
    {
        memset(&op, 0, sizeof(op));
        op.u4_size = sizeof(impeg2d_video_decode_op_t);
        ip.pv_stream_buffer = NULL;
        ip.u4_num_Bytes = 0;
        call_api(dec, &ip, &op);
        if(op.u4_output_present)
            capture_frame(&op, cap, 1);
    } while(op.u4_output_present && cap->count < NUM_PICTURES);

    return cap->count == NUM_PICTURES ? 0 : -1;
}

static void decoder_destroy(decoder_t *dec)
{
    UWORD32 i;
    for(i = 0; i < dec->num_mem_recs; i++)
        free(dec->mem_recs[i].pv_base);
    free(dec->mem_recs);
    free(dec->out_buf);
}

static UWORD8 avg8(UWORD32 a, UWORD32 b)
{
    return (UWORD8)((a + b + 1) >> 1);
}

static UWORD32 clampx(WORD32 x, UWORD32 wd)
{
    if(x < 0)
        return 0;
    if(x >= (WORD32)wd)
        return wd - 1;
    return (UWORD32)x;
}

static const UWORD8 *plane_row(const UWORD8 frame[3][FRAME_BYTES],
                               UWORD32 plane,
                               UWORD32 wd,
                               UWORD32 row)
{
    return frame[plane] + row * wd;
}

/*
 * Validate one displayed frame. Returns 0 on success.
 * ref is the deinterlace-off capture, tst the deinterlace-on capture.
 */
static WORD32 check_frame(const fixture_t *fx,
                          UWORD32 index,
                          const captured_frame_t *ref,
                          const captured_frame_t *tst)
{
    static const UWORD32 wd[3] = {WIDTH, WIDTH / 2, WIDTH / 2};
    static const UWORD32 ht[3] = {HEIGHT, HEIGHT / 2, HEIGHT / 2};
    pic_kind_t kind = fx->expect[index];
    UWORD32 plane, r, c;
    WORD32 first_parity;
    UWORD32 changed = 0;
    UWORD32 edge_checked = 0;

    if(PIC_PROGRESSIVE == kind)
    {
        if(memcmp(ref->planes, tst->planes, sizeof(ref->planes)) != 0)
        {
            printf("  FAIL %s frame %u: progressive frame was modified\n",
                   fx->name, index);
            return -1;
        }
        return 0;
    }

    first_parity = (PIC_INTERLACED_TFF == kind) ? 0 : 1;

    for(plane = 0; plane < 3; plane++)
    {
        for(r = 0; r < ht[plane]; r++)
        {
            const UWORD8 *ref_row = plane_row(ref->planes, plane, wd[plane], r);
            const UWORD8 *tst_row = plane_row(tst->planes, plane, wd[plane], r);

            if((r & 1) == (UWORD32)first_parity)
            {
                /* First display field: physical rows preserved verbatim. */
                if(memcmp(ref_row, tst_row, wd[plane]) != 0)
                {
                    printf("  FAIL %s frame %u plane %u row %u: first field "
                           "modified\n", fx->name, index, plane, r);
                    return -1;
                }
                continue;
            }

            for(c = 0; c < wd[plane]; c++)
            {
                UWORD8 got = tst_row[c];
                UWORD8 expected;

                if(got != ref_row[c])
                    changed++;

                if(r > 0 && r + 1 < ht[plane])
                {
                    const UWORD8 *up = plane_row(ref->planes, plane,
                                                 wd[plane], r - 1);
                    const UWORD8 *dn = plane_row(ref->planes, plane,
                                                 wd[plane], r + 1);
                    UWORD8 v0 = avg8(up[clampx((WORD32)c, wd[plane])],
                                     dn[clampx((WORD32)c, wd[plane])]);
                    UWORD8 vp = avg8(up[clampx((WORD32)c - 1, wd[plane])],
                                     dn[clampx((WORD32)c + 1, wd[plane])]);
                    UWORD8 vn = avg8(up[clampx((WORD32)c + 1, wd[plane])],
                                     dn[clampx((WORD32)c - 1, wd[plane])]);
                    if(got != v0 && got != vp && got != vn)
                    {
                        printf("  FAIL %s frame %u plane %u (%u,%u): rebuilt "
                               "pixel %u not a first-field interpolation\n",
                               fx->name, index, plane, r, c, got);
                        return -1;
                    }
                }
                else
                {
                    /* Image edge: only one real first-field neighbour row,
                     * no read from the other field or padding. */
                    UWORD32 neighbour = (0 == r) ? (r + 1) : (r - 1);
                    const UWORD8 *nb = plane_row(ref->planes, plane,
                                                 wd[plane], neighbour);
                    expected = nb[clampx((WORD32)c, wd[plane])];
                    edge_checked++;
                    if(got != expected)
                    {
                        printf("  FAIL %s frame %u plane %u edge (%u,%u): "
                               "got %u expected %u\n", fx->name, index, plane,
                               r, c, got, expected);
                        return -1;
                    }
                }
            }
        }
    }

    /* Require real interpolation work so transparent passthrough fails. */
    if(changed < 8)
    {
        printf("  FAIL %s frame %u: only %u other-field pixels changed\n",
               fx->name, index, changed);
        return -1;
    }
    if(0 == edge_checked)
    {
        printf("  FAIL %s frame %u: no edge pixel exercised\n",
               fx->name, index);
        return -1;
    }
    return 0;
}

static UWORD8 *read_file(const char *path, UWORD32 *size_out)
{
    FILE *f = fopen(path, "rb");
    UWORD8 *buf;
    long size;

    if(NULL == f)
        return NULL;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if(size <= 0)
    {
        fclose(f);
        return NULL;
    }
    buf = malloc((UWORD32)size);
    if(NULL == buf)
    {
        fclose(f);
        return NULL;
    }
    if(fread(buf, 1, (UWORD32)size, f) != (UWORD32)size)
    {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size_out = (UWORD32)size;
    return buf;
}

int main(int argc, char **argv)
{
    const char *dir;
    decoder_t ref_dec, tst_dec[MAX_CORES];
    capture_t ref_cap, tst_cap[MAX_CORES];
    WORD32 fi, i, failures = 0;
    static const UWORD32 cores[MAX_CORES] = {1, 2};

    if(argc != 2)
    {
        printf("usage: %s <fixture-dir>\n", argv[0]);
        return 2;
    }
    dir = argv[1];

    for(fi = 0; fi < NUM_FIXTURES; fi++)
    {
        char path[512];
        UWORD8 *bitstream;
        UWORD32 size;
        const fixture_t *fx = &fixtures[fi];

        snprintf(path, sizeof(path), "%s/%s.m2v", dir, fx->name);
        bitstream = read_file(path, &size);
        if(NULL == bitstream)
        {
            printf("FAIL cannot read %s\n", path);
            return 2;
        }

        if(decoder_create(&ref_dec, 0, 1) != 0)
        {
            printf("FAIL %s: reference decoder create\n", fx->name);
            free(bitstream);
            return 2;
        }
        if(decoder_run(&ref_dec, bitstream, size, &ref_cap) != 0)
        {
            printf("FAIL %s: reference decode/drain\n", fx->name);
            failures++;
            free(bitstream);
            decoder_destroy(&ref_dec);
            continue;
        }

        for(i = 0; i < MAX_CORES; i++)
        {
            if(decoder_create(&tst_dec[i], 1, cores[i]) != 0)
            {
                printf("FAIL %s: deinterlace decoder create (%u cores)\n",
                       fx->name, cores[i]);
                failures++;
                continue;
            }
            if(decoder_run(&tst_dec[i], bitstream, size, &tst_cap[i]) != 0)
            {
                printf("FAIL %s: deinterlace decode/drain (%u cores)\n",
                       fx->name, cores[i]);
                failures++;
                continue;
            }
        }
        free(bitstream);

        if(0 == failures)
        {
            UWORD32 f;
            for(i = 0; i < MAX_CORES; i++)
            {
                if(tst_cap[i].count != NUM_PICTURES
                   || ref_cap.count != NUM_PICTURES)
                {
                    printf("FAIL %s (%u cores): expected %u frames got ref=%u "
                           "tst=%u\n", fx->name, cores[i], NUM_PICTURES,
                           ref_cap.count, tst_cap[i].count);
                    failures++;
                    continue;
                }
                /* Multi core and single core must agree exactly. */
                if(i > 0 && memcmp(tst_cap[0].frames, tst_cap[i].frames,
                                   sizeof(tst_cap[0].frames)) != 0)
                {
                    printf("FAIL %s: %u-core output differs from 1-core\n",
                           fx->name, cores[i]);
                    failures++;
                }
                for(f = 0; f < NUM_PICTURES; f++)
                {
                    if(check_frame(fx, f, &ref_cap.frames[f],
                                   &tst_cap[i].frames[f]) != 0)
                    {
                        failures++;
                    }
                }
                /* At least one frame of every interlaced fixture is drained. */
                if(tst_cap[i].flush_count == 0)
                {
                    printf("FAIL %s (%u cores): no frame delivered by flush\n",
                           fx->name, cores[i]);
                    failures++;
                }
            }
        }

        for(i = 0; i < MAX_CORES; i++)
            decoder_destroy(&tst_dec[i]);
        decoder_destroy(&ref_dec);

        if(0 == failures)
            printf("PASS %s (%u pictures, %u drained, 1 and %u cores)\n",
                   fx->name, NUM_PICTURES, tst_cap[0].flush_count,
                   cores[MAX_CORES - 1]);
    }

    if(failures)
    {
        printf("DEINTERLACE REGRESSION FAILURES: %d\n", failures);
        return 1;
    }
    printf("ALL DEINTERLACE REGRESSIONS PASSED\n");
    return 0;
}
