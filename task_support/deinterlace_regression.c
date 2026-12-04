/*
 * Copyright (C) 2026 The Android Open Source Project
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
 */

/*
 * deinterlace_regression.c
 *
 * Reproducible regression for the display-output deinterlacer. It drives the
 * decoder public API exactly like the sample application, including the
 * I/P/B reorder delay and the explicit flush (drain) that delivers the last
 * reference pictures, in both the single-core and multi-core strip paths.
 *
 * The four 64x48 YUV420P clips in this directory all contain eight pictures
 * with I/P/B reordering:
 *   progressive.m2v  every picture progressive_frame=1
 *   bff.m2v          interlaced, bottom field first, dark top / bright bottom
 *   tff.m2v          same pixels, interlaced, top field first
 *   mixed.m2v        interlaced with progressive pictures at display order
 *                    3, 5 and 6 (progressive coding-order pictures 1, 4, 6)
 *
 * Checks:
 *   1. Deinterlace off is untouched for every clip (the reference output).
 *   2. Progressive pictures pass through byte-for-byte.
 *   3. On every interlaced picture the first displayed field is byte-exact
 *      against the same input decoded with deinterlace off, on Y, Cb and Cr:
 *      top field = even physical rows, bottom field = odd physical rows.
 *      This holds for both top-field-first and bottom-field-first streams.
 *   4. Second-field pixels that cannot be weaved are reconstructed from the
 *      first field only. Frame zero never has a previous field, so every one
 *      of its second-field pixels is interpolated; the test recomputes the
 *      legal edge-adaptive values (including picture-edge rows) and also
 *      proves the values differ from the coded source, so a whole-frame
 *      passthrough cannot pass.
 *   5. After a progressive picture the weave history is dropped: the next
 *      interlaced picture uses the no-previous-field fallback.
 *   6. Single-core and multi-core strip outputs are identical.
 *   7. At least one frame is delivered through the flush/drain path and the
 *      total frame count is correct, so the last frames use the same rules.
 *
 * Build/run: see task_support/run_regression.sh
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iv_datatypedef.h"
#include "iv.h"
#include "ivd.h"
#include "impeg2d.h"

#define ivd_api_function impeg2d_api_function

#define CLIP_WIDTH   64
#define CLIP_HEIGHT  48
#define CLIP_FRAMES  8
#define FRAME_BYTES  (CLIP_WIDTH * CLIP_HEIGHT * 3 / 2)
#define MAX_FRAMES   16

typedef struct
{
    unsigned char *buf;
    int from_flush;
} captured_frame_t;

typedef struct
{
    iv_obj_t *codec;
    iv_mem_rec_t *mem_records;
    UWORD32 num_mem_records;
    ivd_out_bufdesc_t out_buf;
    unsigned width;
    unsigned height;
    captured_frame_t frames[MAX_FRAMES];
    int num_frames;
    int flush_frames;
} test_decoder_t;

static unsigned char *read_whole_file(const char *path, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    long len;
    unsigned char *buf;

    if(!fp)
    {
        fprintf(stderr, "cannot open %s\n", path);
        return NULL;
    }
    fseek(fp, 0, SEEK_END);
    len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if(len <= 0)
    {
        fclose(fp);
        return NULL;
    }
    buf = (unsigned char *)malloc((size_t)len);
    if(fread(buf, 1, (size_t)len, fp) != (size_t)len)
    {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *out_len = (size_t)len;
    return buf;
}

static void free_decoder(test_decoder_t *td)
{
    UWORD32 i;
    iv_retrieve_mem_rec_ip_t retrieve_ip;
    iv_retrieve_mem_rec_op_t retrieve_op;

    for(i = 0; i < (UWORD32)td->num_frames; i++)
        free(td->frames[i].buf);

    if(td->out_buf.pu1_bufs[0])
    {
        free(td->out_buf.pu1_bufs[0]);
        td->out_buf.pu1_bufs[0] = NULL;
    }

    if(td->codec)
    {
        retrieve_ip.pv_mem_rec_location = td->mem_records;
        retrieve_ip.e_cmd = IV_CMD_RETRIEVE_MEMREC;
        retrieve_ip.u4_size = sizeof(iv_retrieve_mem_rec_ip_t);
        retrieve_op.u4_size = sizeof(iv_retrieve_mem_rec_op_t);
        ivd_api_function(td->codec, (void *)&retrieve_ip, (void *)&retrieve_op);
        for(i = 0; i < retrieve_op.u4_num_mem_rec_filled; i++)
            free(td->mem_records[i].pv_base);
    }
    free(td->mem_records);
}

static int set_params(test_decoder_t *td, IVD_VIDEO_DECODE_MODE_T mode)
{
    ivd_ctl_set_config_ip_t ctl_ip;
    ivd_ctl_set_config_op_t ctl_op;

    memset(&ctl_ip, 0, sizeof(ctl_ip));
    memset(&ctl_op, 0, sizeof(ctl_op));
    ctl_ip.u4_disp_wd = 0;
    ctl_ip.e_frm_skip_mode = IVD_SKIP_NONE;
    ctl_ip.e_frm_out_mode = IVD_DISPLAY_FRAME_OUT;
    ctl_ip.e_vid_dec_mode = mode;
    ctl_ip.e_cmd = IVD_CMD_VIDEO_CTL;
    ctl_ip.e_sub_cmd = IVD_CMD_CTL_SETPARAMS;
    ctl_ip.u4_size = sizeof(ivd_ctl_set_config_ip_t);
    ctl_op.u4_size = sizeof(ivd_ctl_set_config_op_t);

    return ivd_api_function(td->codec, (void *)&ctl_ip, (void *)&ctl_op)
           == IV_SUCCESS;
}

static int set_num_cores(test_decoder_t *td, UWORD32 num_cores)
{
    impeg2d_ctl_set_num_cores_ip_t ctl_ip;
    impeg2d_ctl_set_num_cores_op_t ctl_op;

    memset(&ctl_ip, 0, sizeof(ctl_ip));
    memset(&ctl_op, 0, sizeof(ctl_op));
    ctl_ip.e_cmd = IVD_CMD_VIDEO_CTL;
    ctl_ip.e_sub_cmd =
        (IVD_CONTROL_API_COMMAND_TYPE_T)IMPEG2D_CMD_CTL_SET_NUM_CORES;
    ctl_ip.u4_num_cores = num_cores;
    ctl_ip.u4_size = sizeof(impeg2d_ctl_set_num_cores_ip_t);
    ctl_op.u4_size = sizeof(impeg2d_ctl_set_num_cores_op_t);

    return ivd_api_function(td->codec, (void *)&ctl_ip, (void *)&ctl_op)
           == IV_SUCCESS;
}

static int create_decoder(test_decoder_t *td, UWORD32 deinterlace,
                          UWORD32 num_cores)
{
    iv_num_mem_rec_ip_t get_ip;
    iv_num_mem_rec_op_t get_op;
    impeg2d_fill_mem_rec_ip_t fill_ip;
    impeg2d_fill_mem_rec_op_t fill_op;
    impeg2d_init_ip_t init_ip;
    impeg2d_init_op_t init_op;
    UWORD32 i;
    void *fxns = (void *)&ivd_api_function;

    memset(td, 0, sizeof(*td));

    get_ip.u4_size = sizeof(get_ip);
    get_op.u4_size = sizeof(get_op);
    get_ip.e_cmd = IV_CMD_GET_NUM_MEM_REC;
    if(ivd_api_function(NULL, (void *)&get_ip, (void *)&get_op) != IV_SUCCESS)
        return -1;
    td->num_mem_records = get_op.u4_num_mem_rec;
    td->mem_records = (iv_mem_rec_t *)calloc(td->num_mem_records,
                                             sizeof(iv_mem_rec_t));

    memset(&fill_ip, 0, sizeof(fill_ip));
    memset(&fill_op, 0, sizeof(fill_op));
    fill_ip.s_ivd_fill_mem_rec_ip_t.e_cmd = IV_CMD_FILL_NUM_MEM_REC;
    fill_ip.s_ivd_fill_mem_rec_ip_t.pv_mem_rec_location = td->mem_records;
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_max_frm_wd = CLIP_WIDTH;
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_max_frm_ht = CLIP_HEIGHT;
    fill_ip.u4_share_disp_buf = 0;
    fill_ip.u4_deinterlace = deinterlace;
    fill_ip.u4_keep_threads_active = 0;
    fill_ip.e_output_format = IV_YUV_420P;
    fill_ip.s_ivd_fill_mem_rec_ip_t.u4_size =
        sizeof(impeg2d_fill_mem_rec_ip_t);
    fill_op.s_ivd_fill_mem_rec_op_t.u4_size =
        sizeof(impeg2d_fill_mem_rec_op_t);
    for(i = 0; i < td->num_mem_records; i++)
        td->mem_records[i].u4_size = sizeof(iv_mem_rec_t);

    if(ivd_api_function(NULL, (void *)&fill_ip, (void *)&fill_op) != IV_SUCCESS)
        return -1;
    td->num_mem_records =
        fill_op.s_ivd_fill_mem_rec_op_t.u4_num_mem_rec_filled;

    for(i = 0; i < td->num_mem_records; i++)
    {
        if(posix_memalign(&td->mem_records[i].pv_base,
                          td->mem_records[i].u4_mem_alignment,
                          td->mem_records[i].u4_mem_size) != 0)
            return -1;
    }

    td->codec = (iv_obj_t *)td->mem_records[0].pv_base;
    td->codec->pv_fxns = fxns;
    td->codec->u4_size = sizeof(iv_obj_t);

    memset(&init_ip, 0, sizeof(init_ip));
    memset(&init_op, 0, sizeof(init_op));
    init_ip.s_ivd_init_ip_t.e_cmd = (IVD_API_COMMAND_TYPE_T)IV_CMD_INIT;
    init_ip.s_ivd_init_ip_t.pv_mem_rec_location = td->mem_records;
    init_ip.s_ivd_init_ip_t.u4_frm_max_wd = CLIP_WIDTH;
    init_ip.s_ivd_init_ip_t.u4_frm_max_ht = CLIP_HEIGHT;
    init_ip.u4_share_disp_buf = 0;
    init_ip.u4_deinterlace = deinterlace;
    init_ip.u4_keep_threads_active = 0;
    init_ip.s_ivd_init_ip_t.u4_num_mem_rec = td->num_mem_records;
    init_ip.s_ivd_init_ip_t.e_output_format = IV_YUV_420P;
    init_ip.s_ivd_init_ip_t.u4_size = sizeof(impeg2d_init_ip_t);
    init_op.s_ivd_init_op_t.u4_size = sizeof(impeg2d_init_op_t);
    if(ivd_api_function(td->codec, (void *)&init_ip, (void *)&init_op)
       != IV_SUCCESS)
        return -1;

    if(!set_num_cores(td, num_cores))
        return -1;
    return 0;
}

static int alloc_output(test_decoder_t *td)
{
    size_t y = (size_t)td->width * td->height;
    size_t c = y / 4;
    unsigned char *base;

    if(posix_memalign((void **)&base, 16, y + 2 * c) != 0)
        return -1;
    td->out_buf.u4_num_bufs = 3;
    td->out_buf.u4_min_out_buf_size[0] = (UWORD32)y;
    td->out_buf.u4_min_out_buf_size[1] = (UWORD32)c;
    td->out_buf.u4_min_out_buf_size[2] = (UWORD32)c;
    td->out_buf.pu1_bufs[0] = base;
    td->out_buf.pu1_bufs[1] = base + y;
    td->out_buf.pu1_bufs[2] = base + y + c;
    return 0;
}

static int decode_once(test_decoder_t *td, const unsigned char *data,
                       size_t size, int flush)
{
    ivd_video_decode_ip_t dec_ip;
    ivd_video_decode_op_t dec_op;

    memset(&dec_ip, 0, sizeof(dec_ip));
    memset(&dec_op, 0, sizeof(dec_op));
    dec_ip.e_cmd = IVD_CMD_VIDEO_DECODE;
    dec_ip.u4_ts = 0;
    dec_ip.pv_stream_buffer = (void *)data;
    dec_ip.u4_num_Bytes = (UWORD32)size;
    dec_ip.u4_size = sizeof(ivd_video_decode_ip_t);
    dec_ip.s_out_buffer = td->out_buf;
    dec_op.u4_size = sizeof(ivd_video_decode_op_t);

    /* Header priming and the reorder-priming calls return IV_FAIL while still
     * consuming bytes, so progress is tracked through the output fields rather
     * than the return status. A fatal error code is still a real failure. */
    (void)ivd_api_function(td->codec, (void *)&dec_ip, (void *)&dec_op);
    if(dec_op.u4_error_code & (1u << IVD_FATALERROR))
        return -1;

    if(dec_op.u4_output_present)
    {
        if(td->num_frames >= MAX_FRAMES)
            return -1;
        td->frames[td->num_frames].buf = (unsigned char *)malloc(FRAME_BYTES);
        memcpy(td->frames[td->num_frames].buf,
               dec_op.s_disp_frm_buf.pv_y_buf, FRAME_BYTES);
        td->frames[td->num_frames].from_flush = flush;
        if(flush)
            td->flush_frames++;
        td->num_frames++;
        td->width = dec_op.u4_pic_wd ? dec_op.u4_pic_wd : td->width;
        td->height = dec_op.u4_pic_ht ? dec_op.u4_pic_ht : td->height;
    }
    return (int)dec_op.u4_num_bytes_consumed;
}

/* Feeds the whole stream one picture per call, then drains the reordered
 * reference pictures with flush calls, mirroring the sample application. */
static int decode_clip(test_decoder_t *td, const unsigned char *data,
                       size_t size)
{
    size_t pos = 0;
    int guard = 0;

    if(!set_params(td, IVD_DECODE_HEADER))
        return -1;
    /* Prime the sequence header. The clips have a fixed documented size, so
     * the output buffers are allocated for that size rather than waiting for
     * dimensions to be reported. */
    {
        int consumed = decode_once(td, data, size, 0);
        if(consumed < 0)
            return -1;
        if(consumed == 0)
            consumed = 4;
        pos += (size_t)consumed;
    }

    td->width = CLIP_WIDTH;
    td->height = CLIP_HEIGHT;
    if(alloc_output(td))
        return -1;
    if(!set_params(td, IVD_DECODE_FRAME))
        return -1;

    guard = 0;
    while(pos < size && guard < MAX_FRAMES * 4)
    {
        int consumed = decode_once(td, data + pos, size - pos, 0);
        if(consumed < 0)
            return -1;
        if(consumed == 0)
            consumed = 4;
        pos += (size_t)consumed;
        guard++;
    }

    /* Drain: put the decoder in flush mode and keep calling until no more
     * display frames come out. */
    for(guard = 0; guard < MAX_FRAMES * 4; guard++)
    {
        ivd_ctl_flush_ip_t flush_ip;
        ivd_ctl_flush_op_t flush_op;
        int before = td->num_frames;
        int consumed;

        memset(&flush_ip, 0, sizeof(flush_ip));
        memset(&flush_op, 0, sizeof(flush_op));
        flush_ip.e_cmd = IVD_CMD_VIDEO_CTL;
        flush_ip.e_sub_cmd = IVD_CMD_CTL_FLUSH;
        flush_ip.u4_size = sizeof(ivd_ctl_flush_ip_t);
        flush_op.u4_size = sizeof(ivd_ctl_flush_op_t);
        if(ivd_api_function(td->codec, (void *)&flush_ip,
                            (void *)&flush_op) != IV_SUCCESS)
            return -1;

        consumed = decode_once(td, data, 0, 1);
        if(consumed < 0)
            return -1;
        if(td->num_frames == before)
            break;
    }

    return td->num_frames == CLIP_FRAMES ? 0 : -1;
}

static int clamp_int(int x, int max)
{
    if(x < 0)
        return 0;
    if(x >= max)
        return max - 1;
    return x;
}

/* Plane geometry for component 0=Y, 1=Cb, 2=Cr. */
static void plane_geom(int comp, int *wd, int *ht)
{
    *wd = (0 == comp) ? CLIP_WIDTH : CLIP_WIDTH / 2;
    *ht = (0 == comp) ? CLIP_HEIGHT : CLIP_HEIGHT / 2;
}

static const unsigned char *plane_ptr(const unsigned char *frame, int comp)
{
    if(0 == comp)
        return frame;
    if(1 == comp)
        return frame + CLIP_WIDTH * CLIP_HEIGHT;
    return frame + CLIP_WIDTH * CLIP_HEIGHT + CLIP_WIDTH * CLIP_HEIGHT / 4;
}

/* Returns 1 if value is a legal first-field-only reconstruction for the
 * second-field pixel at (row, col). At picture edges the single adjacent
 * first-field row is reused; otherwise the edge-adaptive average of the two
 * neighbouring first-field rows with horizontal shift in {-1, 0, 1}. */
static int is_legal_interpolation(const unsigned char *ref_frame, int comp,
                                  int row, int col, unsigned char value)
{
    int wd, ht;
    const unsigned char *plane;
    int have_lo;
    int have_hi;
    int s;

    plane_geom(comp, &wd, &ht);
    plane = plane_ptr(ref_frame, comp);
    have_lo = (row - 1 >= 0);
    have_hi = (row + 1 < ht);

    if(have_lo && have_hi)
    {
        for(s = -1; s <= 1; s++)
        {
            int a = plane[(row - 1) * wd + clamp_int(col + s, wd)];
            int b = plane[(row + 1) * wd + clamp_int(col - s, wd)];
            if(value == (unsigned char)((a + b + 1) >> 1))
                return 1;
        }
        return 0;
    }
    if(have_lo)
        return value == plane[(row - 1) * wd + col];
    return value == plane[(row + 1) * wd + col];
}

/* first_parity: 0 = top/even rows first, 1 = bottom/odd rows first.
 * Checks every first-field row of every plane is byte-exact against the
 * deinterlace-off reference. */
static int check_first_field_exact(test_decoder_t *ref, test_decoder_t *tst,
                                   int first_parity)
{
    int f, comp;
    for(f = 0; f < CLIP_FRAMES; f++)
    {
        for(comp = 0; comp < 3; comp++)
        {
            int wd, ht, r, c;
            const unsigned char *rp, *tp;
            plane_geom(comp, &wd, &ht);
            rp = plane_ptr(ref->frames[f].buf, comp);
            tp = plane_ptr(tst->frames[f].buf, comp);
            for(r = 0; r < ht; r++)
            {
                if((r & 1) != first_parity)
                    continue;
                for(c = 0; c < wd; c++)
                {
                    if(rp[r * wd + c] != tp[r * wd + c])
                    {
                        fprintf(stderr,
                                "first field mismatch f=%d comp=%d row=%d col=%d\n",
                                f, comp, r, c);
                        return 0;
                    }
                }
            }
        }
    }
    return 1;
}

/* Frame zero has no previous field, so every second-field pixel is spatially
 * reconstructed from the first field. Require legal interpolation values and
 * that the coded source value was actually changed (no whole-frame passthrough).
 * Covers an interior row and the picture-edge row of every plane. */
static int check_frame_zero_reconstruction(test_decoder_t *ref,
                                           test_decoder_t *tst,
                                           int first_parity)
{
    int comp;
    for(comp = 0; comp < 3; comp++)
    {
        int wd, ht, r, c;
        const unsigned char *rp, *tp;
        plane_geom(comp, &wd, &ht);
        rp = plane_ptr(ref->frames[0].buf, comp);
        tp = plane_ptr(tst->frames[0].buf, comp);
        for(r = 0; r < ht; r++)
        {
            if((r & 1) == first_parity)
                continue;
            for(c = 0; c < wd; c++)
            {
                unsigned char src = rp[r * wd + c];
                unsigned char out = tp[r * wd + c];
                if(!is_legal_interpolation(ref->frames[0].buf, comp, r, c,
                                           out))
                {
                    fprintf(stderr,
                            "illegal reconstruction f=0 comp=%d row=%d col=%d\n",
                            comp, r, c);
                    return 0;
                }
                if(src == out)
                {
                    fprintf(stderr,
                            "second field not reconstructed (passthrough) f=0 comp=%d row=%d col=%d\n",
                            comp, r, c);
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int frames_identical(test_decoder_t *a, test_decoder_t *b)
{
    int f;
    if(a->num_frames != b->num_frames)
        return 0;
    for(f = 0; f < a->num_frames; f++)
    {
        if(memcmp(a->frames[f].buf, b->frames[f].buf, FRAME_BYTES) != 0)
            return 0;
    }
    return 1;
}

static int check_full_passthrough(test_decoder_t *ref, test_decoder_t *tst,
                                  const int *display_frames, int count)
{
    int k;
    for(k = 0; k < count; k++)
    {
        int f = display_frames[k];
        if(memcmp(ref->frames[f].buf, tst->frames[f].buf, FRAME_BYTES) != 0)
        {
            fprintf(stderr, "progressive frame %d was altered\n", f);
            return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    const char *dir;
    char path[512];
    const char *clips[4] = {"progressive", "bff", "tff", "mixed"};
    test_decoder_t ref[4], deint1[4], deint2[4];
    unsigned char *data[4];
    size_t data_len[4];
    int i;
    int failures = 0;
    static const int progressive_display[] = {3, 5, 6};

    if(argc != 2)
    {
        fprintf(stderr, "usage: %s <task_support dir>\n", argv[0]);
        return 2;
    }
    dir = argv[1];

    for(i = 0; i < 4; i++)
    {
        snprintf(path, sizeof(path), "%s/%s.m2v", dir, clips[i]);
        data[i] = read_whole_file(path, &data_len[i]);
        if(!data[i])
            return 2;
    }

    /* Reference: deinterlace off, single core. */
    for(i = 0; i < 4; i++)
    {
        if(create_decoder(&ref[i], 0, 1) ||
           decode_clip(&ref[i], data[i], data_len[i]))
        {
            fprintf(stderr, "reference decode failed for %s\n", clips[i]);
            return 2;
        }
    }

    /* Deinterlace on: single core and multi-core strip paths. */
    for(i = 0; i < 4; i++)
    {
        if(create_decoder(&deint1[i], 1, 1) ||
           decode_clip(&deint1[i], data[i], data_len[i]))
        {
            fprintf(stderr, "single-core deinterlace decode failed for %s\n",
                    clips[i]);
            return 2;
        }
        if(create_decoder(&deint2[i], 1, 2) ||
           decode_clip(&deint2[i], data[i], data_len[i]))
        {
            fprintf(stderr, "multi-core deinterlace decode failed for %s\n",
                    clips[i]);
            return 2;
        }
    }

    /* 1. Progressive clip is byte-identical with deinterlace on/off. */
    if(!frames_identical(&ref[0], &deint1[0]) ||
       !frames_identical(&ref[0], &deint2[0]))
    {
        printf("FAIL progressive passthrough\n");
        failures++;
    }
    else
        printf("PASS progressive passthrough (all %d frames, both paths)\n",
               CLIP_FRAMES);

    /* 2. First-field byte-exact preservation, TFF and BFF, both paths. */
    if(!check_first_field_exact(&ref[1], &deint1[1], 1 /* BFF */) ||
       !check_first_field_exact(&ref[1], &deint2[1], 1) ||
       !check_first_field_exact(&ref[2], &deint1[2], 0 /* TFF */) ||
       !check_first_field_exact(&ref[2], &deint2[2], 0))
    {
        printf("FAIL first field preservation\n");
        failures++;
    }
    else
        printf("PASS first field byte-exact (BFF odd rows, TFF even rows, Y/Cb/Cr)\n");

    /* 3. Frame-zero interpolation is first-field-only and not passthrough. */
    if(!check_frame_zero_reconstruction(&ref[1], &deint1[1], 1) ||
       !check_frame_zero_reconstruction(&ref[1], &deint2[1], 1) ||
       !check_frame_zero_reconstruction(&ref[2], &deint1[2], 0) ||
       !check_frame_zero_reconstruction(&ref[2], &deint2[2], 0))
    {
        printf("FAIL second field reconstruction\n");
        failures++;
    }
    else
        printf("PASS second field reconstructed from first field (incl. edges)\n");

    /* 4. Mixed clip: progressive display frames pass through, the rest keep
     *    their first field, and history resets after a progressive picture. */
    if(!check_full_passthrough(&ref[3], &deint1[3], progressive_display, 3) ||
       !check_full_passthrough(&ref[3], &deint2[3], progressive_display, 3))
    {
        printf("FAIL mixed progressive passthrough\n");
        failures++;
    }
    else
        printf("PASS mixed clip progressive frames pass through unchanged\n");

    /* Interlaced display frames in the mixed clip are 0,1,2,4,7; frame 4 and
     * 7 follow a progressive picture or the drain boundary and must use the
     * no-previous-field fallback (fully reconstructed second field). */
    {
        static const int interlaced_display[] = {0, 1, 2, 4, 7};
        int k, ok = 1;
        for(k = 0; k < 5 && ok; k++)
        {
            int f = interlaced_display[k];
            int comp;
            for(comp = 0; comp < 3 && ok; comp++)
            {
                int wd, ht, r, c;
                const unsigned char *rp, *tp;
                plane_geom(comp, &wd, &ht);
                rp = plane_ptr(ref[3].frames[f].buf, comp);
                tp = plane_ptr(deint1[3].frames[f].buf, comp);
                for(r = 1; r < ht; r += 2)   /* BFF first field = odd rows */
                    for(c = 0; c < wd; c++)
                        if(rp[r * wd + c] != tp[r * wd + c])
                            ok = 0;
            }
        }
        if(!ok)
        {
            printf("FAIL mixed interlaced first field\n");
            failures++;
        }
        else
            printf("PASS mixed clip interlaced first field preserved\n");

        /* Fallback: frames 0, 4, 7 have no usable previous field, so their
         * even (second) rows must not retain any coded second-field pixel. */
        {
            static const int fallback_frames[] = {0, 4, 7};
            int fk, any_weave = 0;
            for(fk = 0; fk < 3; fk++)
            {
                int f = fallback_frames[fk];
                int comp;
                for(comp = 0; comp < 3; comp++)
                {
                    int wd, ht, r, c;
                    const unsigned char *rp, *tp;
                    plane_geom(comp, &wd, &ht);
                    rp = plane_ptr(ref[3].frames[f].buf, comp);
                    tp = plane_ptr(deint1[3].frames[f].buf, comp);
                    for(r = 0; r < ht; r += 2)
                        for(c = 0; c < wd; c++)
                            if(rp[r * wd + c] == tp[r * wd + c])
                                any_weave = 1;
                }
            }
            if(any_weave)
            {
                printf("FAIL no-previous-field fallback (weave where forbidden)\n");
                failures++;
            }
            else
                printf("PASS no-previous-field fallback after start/progressive/drain\n");
        }
    }

    /* 5. Single-core and multi-core strip outputs are identical. */
    for(i = 0; i < 4; i++)
    {
        if(!frames_identical(&deint1[i], &deint2[i]))
        {
            printf("FAIL single/multi core mismatch on %s\n", clips[i]);
            failures++;
        }
    }
    if(!failures)
        printf("PASS single-core and multi-core strip paths identical\n");

    /* 6. Drain delivery: the B-reorder tail must arrive through flush. */
    for(i = 0; i < 4; i++)
    {
        if(deint1[i].flush_frames < 1 || deint1[i].num_frames != CLIP_FRAMES)
        {
            printf("FAIL drain for %s (flush frames=%d total=%d)\n",
                   clips[i], deint1[i].flush_frames, deint1[i].num_frames);
            failures++;
        }
    }
    if(!failures)
        printf("PASS drain delivers the reordered tail (same deinterlace rules)\n");

    for(i = 0; i < 4; i++)
    {
        free(data[i]);
        free_decoder(&ref[i]);
        free_decoder(&deint1[i]);
        free_decoder(&deint2[i]);
    }

    if(failures)
    {
        printf("\nDEINTERLACE REGRESSION: %d CHECK GROUP(S) FAILED\n", failures);
        return 1;
    }
    printf("\nDEINTERLACE REGRESSION: ALL CHECKS PASSED\n");
    return 0;
}
