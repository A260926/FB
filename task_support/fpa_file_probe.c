/*
 * fpa_file_probe.c - Example/utility: walk an Annex-B H.264 file with
 * h264bitstream and print the Frame Packing Arrangement SEI messages
 * (payloadType 45) decoded through the typed fpa_sei API.
 *
 * This is the "read side" companion to task_support/fpa_demo.c: it shows
 * how an application extracts typed D.1.26 arrangements from a real
 * bitstream.  The presentation-order resolution (fpa_resolver) is driven
 * by the decoder output POCs supplied by the caller, as demonstrated in
 * fpa_demo.c.
 *
 * Build (from repo root):
 *   cc -std=c99 -O2 -DHAVE_SEI=1 -I. \
 *      task_support/fpa_file_probe.c fpa_sei.c h264_stream.c h264_sei.c h264_nal.c \
 *      -lm -o .task-build/fpa-file-probe
 *   .task-build/fpa-file-probe path/to/clip.264
 *
 * This file is part of the h264bitstream task work and is released under
 * the same LGPL terms as the library.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "h264_stream.h"
#include "h264_sei.h"
#include "fpa_sei.h"

static uint8_t* read_file(const char* path, long* out_len)
{
    FILE* f = fopen(path, "rb");
    long n;
    uint8_t* buf;
    if (!f) { perror("fopen"); return NULL; }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    n = ftell(f);
    if (n < 0) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    buf = (uint8_t*)malloc((size_t)n > 0 ? (size_t)n : 1);
    if (buf == NULL) { fclose(f); return NULL; }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n)
    {
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *out_len = n;
    return buf;
}

static int is_start_code(const uint8_t* b, long i, long len, int* plen)
{
    if (i + 3 < len && b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1)
    {
        *plen = 3;
        return 1;
    }
    if (i + 4 < len && b[i] == 0 && b[i + 1] == 0 &&
        b[i + 2] == 0 && b[i + 3] == 1)
    {
        *plen = 4;
        return 1;
    }
    return 0;
}

int main(int argc, char** argv)
{
    long len, i = 0;
    int nal_idx = 0;
    uint8_t* buf;
    h264_stream_t* h;

    if (argc < 2)
    {
        fprintf(stderr, "usage: %s file.264\n", argv[0]);
        return 2;
    }

    buf = read_file(argv[1], &len);
    if (buf == NULL) return 1;
    h = h264_new();
    if (h == NULL) { free(buf); return 1; }

    while (i < len - 3)
    {
        int plen = 0;
        long sc = i, nh, next, j;

        if (!is_start_code(buf, i, len, &plen)) { i++; continue; }
        nh = sc + plen;

        next = len;
        for (j = nh; j < len - 3; j++)
        {
            int dummy;
            if (is_start_code(buf, j, len, &dummy)) { next = j; break; }
        }

        if (next - nh > 0)
        {
            int rc = read_nal_unit(h, buf + nh, (int)(next - nh));
            if (rc > 0 && h->nal->nal_unit_type == NAL_UNIT_TYPE_SEI)
            {
                int k;
                for (k = 0; k < h->num_seis; k++)
                {
                    sei_t* s = h->seis[k];
                    if (s->payloadType == FPA_SEI_PAYLOAD_TYPE)
                    {
                        fpa_message_t m;
                        int dr = fpa_sei_decode(s, &m);
                        printf("NAL#%d FPA decode_rc=%d id=%u cancel=%d "
                               "type=%u(%s) quinc=%d interp=%u grid=%d "
                               "period=%u ext=%d\n",
                               nal_idx, dr, m.arrangement_id, m.cancel_flag,
                               m.arrangement_type,
                               fpa_arrangement_type_name(m.arrangement_type),
                               m.quincunx_sampling_flag,
                               m.content_interpretation_type,
                               m.grid_present, m.repetition_period,
                               m.extension_flag);
                    }
                    else
                    {
                        printf("NAL#%d SEI type=%d size=%d (raw payload access)\n",
                               nal_idx, s->payloadType, s->payloadSize);
                    }
                }
            }
            nal_idx++;
        }
        i = next;
    }

    h264_free(h);
    free(buf);
    return 0;
}
