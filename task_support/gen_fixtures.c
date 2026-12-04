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
 * gen_fixtures.c
 *
 * Derives the top-field-first and the mixed progressive/interlaced regression
 * streams from the checked-in bottom-field-first clip (bff.m2v) by editing
 * picture-coding-extension header bits only. No pixel data is touched, so a
 * normal decode of every generated stream is byte-for-byte identical to the
 * BFF clip and the streams keep their I/P/B display reordering.
 *
 * Picture coding extension payload (MPEG-2, MSB first), relative to the first
 * payload byte after start code 00 00 01 B5:
 *   bits 0..3   extension_start_code_identifier (8)
 *   bits 4..19  four f_code values
 *   bits 20..21 intra_dc_precision
 *   bits 22..23 picture_structure (3 = frame picture)
 *   bit  24     top_field_first            -> payload byte 3, mask 0x80
 *   bits 25..31 frame_pred_frame_dct ... chroma_420_type
 *   bit  32     progressive_frame          -> payload byte 4, mask 0x80
 *
 * usage: gen_fixtures <bff.m2v> <tff_out.m2v> <mixed_out.m2v>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIC_CODING_EXT_CODE 0xB5u

/* Pictures flagged progressive in the mixed stream, indexed by coding order
 * (the order the picture start codes appear in the elementary stream).
 * The clip's coding order is I0 P3 B1 B2 P6 B4 B5 P7, so these land on
 * display-order frames 3, 5 and 6 and sit between interlaced pictures. */
static const int mixed_progressive_coding_idx[] = {1, 4, 6};

static int is_mixed_progressive(int idx)
{
    size_t i;
    for(i = 0; i < sizeof(mixed_progressive_coding_idx) /
                    sizeof(mixed_progressive_coding_idx[0]); i++)
    {
        if(mixed_progressive_coding_idx[i] == idx)
            return 1;
    }
    return 0;
}

static unsigned char *read_file(const char *path, size_t *out_len)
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
    if(!buf)
    {
        fclose(fp);
        return NULL;
    }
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

static int write_file(const char *path, const unsigned char *buf, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if(!fp)
    {
        fprintf(stderr, "cannot write %s\n", path);
        return -1;
    }
    if(fwrite(buf, 1, len, fp) != len)
    {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return 0;
}

int main(int argc, char **argv)
{
    size_t len;
    unsigned char *src, *tff, *mixed;
    size_t i;
    int pic_idx = -1;

    if(argc != 4)
    {
        fprintf(stderr,
                "usage: %s <bff.m2v> <tff_out.m2v> <mixed_out.m2v>\n",
                argv[0]);
        return 2;
    }

    src = read_file(argv[1], &len);
    if(!src)
        return 2;
    tff = (unsigned char *)malloc(len);
    mixed = (unsigned char *)malloc(len);
    if(!tff || !mixed)
        return 2;
    memcpy(tff, src, len);
    memcpy(mixed, src, len);

    for(i = 0; i + 3 < len; i++)
    {
        if(src[i] == 0 && src[i + 1] == 0 && src[i + 2] == 1 &&
           src[i + 3] == PIC_CODING_EXT_CODE &&
           (src[i + 4] >> 4) == 8 /* picture coding extension id */)
        {
            pic_idx++;
            /* payload starts at i + 4 */
            tff[i + 7] |= 0x80;   /* top_field_first = 1 */

            if(is_mixed_progressive(pic_idx))
                mixed[i + 8] |= 0x80;   /* progressive_frame = 1 */
            else
                mixed[i + 8] &= (unsigned char)~0x80;
        }
    }

    if(pic_idx + 1 != 8)
    {
        fprintf(stderr,
                "expected 8 picture coding extensions, found %d in %s\n",
                pic_idx + 1, argv[1]);
        return 2;
    }

    if(write_file(argv[2], tff, len) || write_file(argv[3], mixed, len))
        return 2;

    free(src);
    free(tff);
    free(mixed);
    printf("generated %s (all pictures top-field-first) and %s "
           "(progressive coding-order pictures 1,4,6)\n", argv[2], argv[3]);
    return 0;
}
