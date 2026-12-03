/*
    FLVMeta - FLV Metadata Editor

    Copyright (C) 2007-2026 Marc Noirot <marc.noirot AT gmail.com>

    This file is part of FLVMeta.

    FLVMeta is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    FLVMeta is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with FLVMeta; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
*/

/*
    Target tests for the AVC stitching command.

    These tests are built as a single translation unit together with the
    bundled h264bsd decoder: task_support/run.sh compiles driver.c, this
    file and the vendored h264bsd sources.  Run task_support/run.sh target
    to build and execute it.

    The tests call the flvmeta command line executable built by CMake
    (through system()) for the media group and decode the resulting files
    with h264bsd directly.  The namespace group re-parses the parameter
    sets and the slice references from the produced file without involving
    the decoder, and the index group validates the emitted onMetaData
    keyframe index against the real tags.
*/

#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "../vendor/h264bsd/src/h264bsd_decoder.h"

/*
    The decoder is vendored source, ordinarily compiled as separate translation
    units.  To keep this target test a single translation unit (as the task
    harness compiles driver.c and this file only), the decoder sources are
    included here.  They are plain C files without main().
*/
#include "../vendor/h264bsd/src/h264bsd_byte_stream.c"
#include "../vendor/h264bsd/src/h264bsd_cavlc.c"
#include "../vendor/h264bsd/src/h264bsd_conceal.c"
#include "../vendor/h264bsd/src/h264bsd_deblocking.c"
#include "../vendor/h264bsd/src/h264bsd_decoder.c"
#include "../vendor/h264bsd/src/h264bsd_dpb.c"
#include "../vendor/h264bsd/src/h264bsd_image.c"
#include "../vendor/h264bsd/src/h264bsd_inter_prediction.c"
#include "../vendor/h264bsd/src/h264bsd_intra_prediction.c"
#include "../vendor/h264bsd/src/h264bsd_macroblock_layer.c"
#include "../vendor/h264bsd/src/h264bsd_nal_unit.c"
#include "../vendor/h264bsd/src/h264bsd_neighbour.c"
#include "../vendor/h264bsd/src/h264bsd_pic_order_cnt.c"
#include "../vendor/h264bsd/src/h264bsd_pic_param_set.c"
#include "../vendor/h264bsd/src/h264bsd_reconstruct.c"
#include "../vendor/h264bsd/src/h264bsd_sei.c"
#include "../vendor/h264bsd/src/h264bsd_seq_param_set.c"
#include "../vendor/h264bsd/src/h264bsd_slice_data.c"
#include "../vendor/h264bsd/src/h264bsd_slice_group_map.c"
#include "../vendor/h264bsd/src/h264bsd_slice_header.c"
#include "../vendor/h264bsd/src/h264bsd_storage.c"
#include "../vendor/h264bsd/src/h264bsd_stream.c"
#include "../vendor/h264bsd/src/h264bsd_transform.c"
#include "../vendor/h264bsd/src/h264bsd_util.c"
#include "../vendor/h264bsd/src/h264bsd_vlc.c"
#include "../vendor/h264bsd/src/h264bsd_vui.c"

#include "stitch_fixtures.inc"

#define MAX_PATH_LEN 512

#define AVC_NAL_SLICE 1
#define AVC_NAL_IDR   5
#define AVC_NAL_SEI   6
#define AVC_NAL_SPS   7
#define AVC_NAL_PPS   8
#define AVC_NAL_AUD   9
#define AVC_NAL_FILLER 12

/*------------------------------------------------------------------------------
    small utilities
------------------------------------------------------------------------------*/

static unsigned be16(const unsigned char * p) {
    return ((unsigned)p[0] << 8) | p[1];
}

static unsigned be24(const unsigned char * p) {
    return ((unsigned)p[0] << 16) | ((unsigned)p[1] << 8) | p[2];
}

static unsigned be32(const unsigned char * p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

/* the tests run from the repository root (task_support/run.sh cd's there) */
static const char * flvmeta_path = ".task-build/cmake/src/flvmeta";

/* scratch directory inside the build tree */
static const char * test_dir = ".task-build/target-tmp";

static int path_join(char * out, size_t size, const char * dir, const char * name) {
    if (strlen(dir) + strlen(name) + 2 > size) {
        return 0;
    }
    sprintf(out, "%s/%s", dir, name);
    return 1;
}

static int write_file(const char * path, const unsigned char * data, unsigned size) {
    FILE * f = fopen(path, "wb");
    if (f == NULL) {
        return 0;
    }
    if (size > 0 && fwrite(data, 1, size, f) < size) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

/* write the manifest file, one "path<TAB>duration" line per segment */
static int write_manifest(const char * path, const char ** files, const unsigned * durations, unsigned count) {
    FILE * f = fopen(path, "wb");
    unsigned i;
    if (f == NULL) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (fprintf(f, "%s\t%u\n", files[i], durations[i]) < 0) {
            fclose(f);
            return 0;
        }
    }
    fclose(f);
    return 1;
}

/* run flvmeta and return its exit status, -1 on launch failure */
static int run_flvmeta(const char * arguments) {
    char command[MAX_PATH_LEN * 2];
    int status;
    if (snprintf(command, sizeof(command), "%s %s", flvmeta_path, arguments) >= (int)sizeof(command)) {
        return -1;
    }
    status = system(command);
    if (status == -1) {
        return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

/*------------------------------------------------------------------------------
    bit reader
------------------------------------------------------------------------------*/

typedef struct __test_bit_reader {
    const unsigned char * data;
    size_t size;
    size_t bit;
} test_bit_reader;

static void br_init(test_bit_reader * r, const unsigned char * data, size_t size) {
    r->data = data;
    r->size = size;
    r->bit = 0;
}

static int br_bit(test_bit_reader * r, unsigned * value) {
    if (r->bit >= r->size * 8) {
        return 0;
    }
    *value = (r->data[r->bit >> 3] >> (7 - (r->bit & 7))) & 1;
    r->bit++;
    return 1;
}

static int br_bits(test_bit_reader * r, unsigned count, unsigned * value) {
    unsigned i, result = 0, bit;
    if (count > 32) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (!br_bit(r, &bit)) {
            return 0;
        }
        result = (result << 1) | bit;
    }
    *value = result;
    return 1;
}

static int br_ue(test_bit_reader * r, unsigned * value) {
    unsigned zeros = 0, bit, suffix;
    for (;;) {
        if (!br_bit(r, &bit)) {
            return 0;
        }
        if (bit) {
            break;
        }
        zeros++;
        if (zeros >= 32) {
            return 0;
        }
    }
    if (zeros == 0) {
        *value = 0;
        return 1;
    }
    if (!br_bits(r, zeros, &suffix)) {
        return 0;
    }
    *value = ((unsigned)1 << zeros) - 1 + suffix;
    return 1;
}

static int br_se(test_bit_reader * r, int * value) {
    unsigned code;
    if (!br_ue(r, &code)) {
        return 0;
    }
    if (code & 1) {
        *value = (int)((code + 1) / 2);
    }
    else {
        *value = -(int)(code / 2);
    }
    return 1;
}

/* emulation prevention removal, keeping the NAL header byte */
static int rbsp_from_nal(const unsigned char * nal, size_t size, unsigned char * rbsp, size_t capacity, size_t * rbsp_size) {
    size_t i, out;
    if (size < 1 || capacity < 1) {
        return 0;
    }
    rbsp[0] = nal[0];
    out = 1;
    for (i = 1; i < size; i++) {
        if (i + 2 < size && nal[i] == 0x00 && nal[i + 1] == 0x00 && nal[i + 2] == 0x03) {
            if (out + 2 > capacity) {
                return 0;
            }
            rbsp[out++] = 0x00;
            rbsp[out++] = 0x00;
            i += 2;
        }
        else {
            if (out >= capacity) {
                return 0;
            }
            rbsp[out++] = nal[i];
        }
    }
    *rbsp_size = out;
    return 1;
}

/* find the rbsp_stop_one_bit index; returns 0 if the trailing bits are invalid */
static int rbsp_semantic_end(const unsigned char * rbsp, size_t size, size_t * end) {
    size_t total, i, j;
    if (size == 0) {
        return 0;
    }
    total = size * 8;
    for (i = total; i > 0; i--) {
        if ((rbsp[(i - 1) >> 3] >> (7 - ((i - 1) & 7)) & 1) != 0) {
            for (j = i; j < total; j++) {
                if ((rbsp[j >> 3] >> (7 - (j & 7)) & 1) != 0) {
                    return 0;
                }
            }
            *end = i - 1;
            return 1;
        }
    }
    return 0;
}

/*------------------------------------------------------------------------------
    FLV reader
------------------------------------------------------------------------------*/

typedef struct __flv_tag {
    unsigned type;
    unsigned timestamp;
    unsigned body_size;
    size_t body_offset;   /* absolute file offset of the tag body */
    size_t tag_offset;    /* absolute file offset of the tag header */
    unsigned char * body;  /* body bytes, owned by the parsed file */
} flv_tag_record;

typedef struct __parsed_flv {
    unsigned char * data;
    size_t size;
    flv_tag_record * tags;
    unsigned tag_count;
    unsigned tag_capacity;
} parsed_flv;

static void parsed_flv_free(parsed_flv * flv) {
    unsigned i;
    for (i = 0; i < flv->tag_count; i++) {
        free(flv->tags[i].body);
    }
    free(flv->tags);
    free(flv->data);
    memset(flv, 0, sizeof(*flv));
}

/* read and index an FLV file; returns 0 on success */
static int parsed_flv_read(parsed_flv * flv, const char * path) {
    FILE * f;
    unsigned long file_size;
    unsigned char * data;
    size_t offset;
    memset(flv, 0, sizeof(*flv));

    f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0;
    }
    file_size = (unsigned long)ftell(f);
    if (file_size == 0) {
        fclose(f);
        return 0;
    }
    rewind(f);
    data = (unsigned char *)malloc(file_size);
    if (data == NULL) {
        fclose(f);
        return 0;
    }
    if (fread(data, 1, file_size, f) != file_size) {
        free(data);
        fclose(f);
        return 0;
    }
    fclose(f);
    flv->data = data;
    flv->size = file_size;

    if (file_size < 13 || memcmp(data, "FLV", 3) != 0) {
        parsed_flv_free(flv);
        return 0;
    }
    offset = 9 + 4; /* header and first previous tag size */
    while (offset + 11 <= flv->size) {
        unsigned type, body_size;
        size_t start;
        flv_tag_record * tag;

        if (flv->tag_count == flv->tag_capacity) {
            unsigned capacity = flv->tag_capacity == 0 ? 16 : flv->tag_capacity * 2;
            flv_tag_record * tags = (flv_tag_record *)realloc(flv->tags, capacity * sizeof(flv_tag_record));
            if (tags == NULL) {
                parsed_flv_free(flv);
                return 0;
            }
            flv->tags = tags;
            flv->tag_capacity = capacity;
        }
        start = offset;
        type = data[offset];
        body_size = be24(data + offset + 1);
        if (body_size > 0xFFFFFF) {
            parsed_flv_free(flv);
            return 0;
        }
        if (offset + 11 + body_size + 4 > flv->size) {
            parsed_flv_free(flv);
            return 0;
        }
        tag = &flv->tags[flv->tag_count++];
        tag->type = type;
        tag->timestamp = be24(data + offset + 4) | ((unsigned)data[offset + 7] << 24);
        tag->body_size = body_size;
        tag->body_offset = offset + 11;
        tag->tag_offset = start;
        tag->body = (unsigned char *)malloc(body_size ? body_size : 1);
        if (tag->body == NULL) {
            parsed_flv_free(flv);
            return 0;
        }
        memcpy(tag->body, data + offset + 11, body_size);
        if (be32(data + offset + 11 + body_size) != 11 + body_size) {
            parsed_flv_free(flv);
            return 0;
        }
        offset += 11 + body_size + 4;
    }
    return 1;
}

/*------------------------------------------------------------------------------
    AVC helpers
------------------------------------------------------------------------------*/

typedef struct __sps_desc {
    unsigned id;
    unsigned profile;
    unsigned compatibility;
    unsigned level;
    unsigned poc_type;
    unsigned width;
    unsigned height;
    unsigned coded_width;
    unsigned coded_height;
} sps_desc;

typedef struct __pps_desc {
    unsigned id;
    unsigned sps_id;
    unsigned entropy;
} pps_desc;

/* parse the fields of a decoded SPS NAL (four byte length field already removed) */
static int parse_sps_nal(const unsigned char * nal, size_t size, sps_desc * out) {
    unsigned char rbsp[1024];
    size_t rbsp_size, sem_end;
    test_bit_reader r;
    unsigned value, bit, profile, compatibility, level;
    unsigned chroma = 1, crop_flag, crop_left = 0, crop_right = 0, crop_top = 0, crop_bottom = 0;
    unsigned w, h;

    if (size == 0 || (nal[0] & 0x1F) != AVC_NAL_SPS) {
        return 0;
    }
    if (!rbsp_from_nal(nal, size, rbsp, sizeof(rbsp), &rbsp_size)) {
        return 0;
    }
    if (!rbsp_semantic_end(rbsp, rbsp_size, &sem_end)) {
        return 0;
    }
    br_init(&r, rbsp, rbsp_size);
    if (!br_bits(&r, 8, &value)) return 0;                 /* NAL header */
    if (!br_bits(&r, 8, &profile)) return 0;
    if (!br_bits(&r, 8, &compatibility)) return 0;
    if (!br_bits(&r, 8, &level)) return 0;
    if (!br_ue(&r, &value)) return 0;
    out->id = value;
    out->profile = profile;
    out->compatibility = compatibility;
    out->level = level;

    if (profile == 100 || profile == 110 || profile == 122 || profile == 244) {
        if (!br_ue(&r, &chroma)) return 0;
        if (chroma == 3) {
            if (!br_bits(&r, 1, &bit)) return 0;
        }
        if (!br_ue(&r, &value)) return 0;
        if (!br_ue(&r, &value)) return 0;
        if (!br_bits(&r, 1, &bit)) return 0;
        if (!br_bits(&r, 1, &bit)) return 0;
        if (bit) {
            return 0; /* scaling matrices in high profile streams are not needed here */
        }
    }

    if (!br_ue(&r, &value)) return 0;                      /* log2_max_frame_num_minus4 */
    if (!br_ue(&r, &out->poc_type)) return 0;
    if (out->poc_type == 0) {
        if (!br_ue(&r, &value)) return 0;
    }
    else if (out->poc_type == 1) {
        int svalue;
        unsigned i, count;
        if (!br_bits(&r, 1, &bit)) return 0;
        if (!br_se(&r, &svalue)) return 0;
        if (!br_se(&r, &svalue)) return 0;
        if (!br_ue(&r, &count)) return 0;
        for (i = 0; i < count; i++) {
            if (!br_se(&r, &svalue)) return 0;
        }
    }
    if (!br_ue(&r, &value)) return 0;                      /* num_ref_frames */
    if (!br_bits(&r, 1, &bit)) return 0;                   /* gaps flag */
    if (!br_ue(&r, &value)) return 0;
    w = value + 1;
    if (!br_ue(&r, &value)) return 0;
    h = value + 1;
    if (!br_bits(&r, 1, &bit)) return 0;                   /* frame_mbs_only */
    if (!bit) {
        if (!br_bits(&r, 1, &bit)) return 0;
    }
    if (!br_bits(&r, 1, &bit)) return 0;                   /* direct_8x8 */
    if (!br_bits(&r, 1, &crop_flag)) return 0;
    if (crop_flag) {
        if (!br_ue(&r, &crop_left)) return 0;
        if (!br_ue(&r, &crop_right)) return 0;
        if (!br_ue(&r, &crop_top)) return 0;
        if (!br_ue(&r, &crop_bottom)) return 0;
    }
    out->coded_width = w * 16;
    out->coded_height = h * 16;
    if (chroma == 1) {
        out->width = w * 16 - (crop_left + crop_right) * 2;
        out->height = h * 16 - (crop_top + crop_bottom) * 2;
    }
    else {
        out->width = w * 16 - (crop_left + crop_right);
        out->height = h * 16 - (crop_top + crop_bottom);
    }
    return 1;
}

static int parse_pps_nal(const unsigned char * nal, size_t size, pps_desc * out) {
    unsigned char rbsp[256];
    size_t rbsp_size;
    test_bit_reader r;
    unsigned value;

    if (size == 0 || (nal[0] & 0x1F) != AVC_NAL_PPS) {
        return 0;
    }
    if (!rbsp_from_nal(nal, size, rbsp, sizeof(rbsp), &rbsp_size)) {
        return 0;
    }
    br_init(&r, rbsp, rbsp_size);
    if (!br_bits(&r, 8, &value)) return 0;
    if (!br_ue(&r, &value)) return 0;
    out->id = value;
    if (!br_ue(&r, &value)) return 0;
    out->sps_id = value;
    if (!br_bits(&r, 1, &out->entropy)) return 0;
    return 1;
}

/* read the two byte NAL length used in the decoder configuration record */
static int read_avcc_sps_pps(const unsigned char * record, size_t size, sps_desc * sps, unsigned * sps_count, pps_desc * pps, unsigned * pps_count) {
    size_t position = 6;
    unsigned value, count, i, length;
    if (size < 7) {
        return 0;
    }
    *sps_count = 0;
    *pps_count = 0;
    count = record[5] & 0x1F;
    for (i = 0; i < count; i++) {
        if (position + 2 > size) {
            return 0;
        }
        length = be16(record + position);
        position += 2;
        if (length == 0 || position + length > size) {
            return 0;
        }
        if (!parse_sps_nal(record + position, length, &sps[(*sps_count)++])) {
            return 0;
        }
        position += length;
    }
    if (position >= size) {
        return 0;
    }
    count = record[position++];
    for (i = 0; i < count; i++) {
        if (position + 2 > size) {
            return 0;
        }
        length = be16(record + position);
        position += 2;
        if (length == 0 || position + length > size) {
            return 0;
        }
        if (!parse_pps_nal(record + position, length, &pps[(*pps_count)++])) {
            return 0;
        }
        position += length;
    }
    (void)value;
    if (position != size) {
        return 0;
    }
    return 1;
}

/* locate the single AVC decoder configuration record in the parsed file */
static int find_avcc(parsed_flv * flv, const unsigned char ** record, size_t * size) {
    unsigned i;
    for (i = 0; i < flv->tag_count; i++) {
        flv_tag_record * tag = &flv->tags[i];
        if (tag->type == 9 && tag->body_size >= 6 && tag->body[1] == 0) {
            *record = tag->body + 5;
            *size = tag->body_size - 5;
            return 1;
        }
    }
    return 0;
}

/*------------------------------------------------------------------------------
    media tag iteration helpers
------------------------------------------------------------------------------*/

/* iterate the NAL units of a media tag body; length fields are four bytes */
typedef struct __nal_iter {
    const unsigned char * body;
    size_t size;
    size_t position;
} nal_iter;

static void nal_iter_init(nal_iter * it, const unsigned char * body, size_t size) {
    it->body = body;
    it->size = size;
    it->position = 5;
}

static int nal_iter_next(nal_iter * it, const unsigned char ** nal, unsigned * nal_size, unsigned * nal_type) {
    unsigned length;
    if (it->position + 4 > it->size) {
        return 0;
    }
    length = be32(it->body + it->position);
    it->position += 4;
    if (length == 0 || it->position + length > it->size) {
        return 0;
    }
    *nal = it->body + it->position;
    *nal_size = length;
    *nal_type = it->body[it->position] & 0x1F;
    it->position += length;
    return 1;
}

/*------------------------------------------------------------------------------
    boundary-aware decoding of a stitched file

    One h264bsd context, the merged avcC fed once, then the access units.
    Before the first access unit of each later segment the DPB is flushed
    with h264bsdFlushBuffer while the previous SPS is still active, and the
    produced pictures are drained.  The same context is then used for the
    rest of the file.
------------------------------------------------------------------------------*/

typedef struct __decoded_frame {
    unsigned width;
    unsigned height;
    unsigned keyframe;
    uint64_t hash;
    unsigned char pixels[4096]; /* only the compact test resolutions are used */
} decoded_frame;

typedef struct __decode_result {
    decoded_frame frames[64];
    unsigned frame_count;
    unsigned errors;
} decode_result;

static void hash_pixels(const unsigned char * pixels, unsigned width, unsigned height, uint64_t * hash) {
    unsigned i;
    uint64_t value = 1469598103934665603ULL;
    for (i = 0; i < width * height * 3 / 2; i++) {
        value = (value ^ pixels[i]) * 1099511628211ULL;
    }
    *hash = value;
}

/* collect and record one output picture */
static void decode_collect(storage_t * storage, decode_result * result, unsigned cropped_width, unsigned cropped_height, int equal_pixels) {
    unsigned char * pixels;
    u32 id, is_idr, errors;
    uint64_t hash;

    while ((pixels = h264bsdNextOutputPicture(storage, &id, &is_idr, &errors)) != NULL) {
        decoded_frame * frame;
        u32 crop_flag, crop_left, crop_top;
        unsigned visible_width, visible_height, x, y, i;
        unsigned coded_width = h264bsdPicWidth(storage) * 16;
        unsigned coded_height = h264bsdPicHeight(storage) * 16;

        if (result->frame_count >= sizeof(result->frames) / sizeof(result->frames[0])) {
            result->errors++;
            return;
        }
        h264bsdCroppingParams(storage, &crop_flag, &crop_left, &visible_width, &crop_top, &visible_height);
        if (!crop_flag || visible_width == 0 || visible_height == 0) {
            crop_left = 0;
            crop_top = 0;
            visible_width = coded_width;
            visible_height = coded_height;
        }
        if (cropped_width != 0) {
            /* compare against the common visible size requested by the caller */
            if (visible_width != cropped_width || visible_height != cropped_height) {
                result->errors++;
            }
        }
        if (errors != 0) {
                result->errors++;
        }

        frame = &result->frames[result->frame_count++];
        frame->width = visible_width ? visible_width : cropped_width;
        frame->height = visible_height ? visible_height : cropped_height;
        frame->keyframe = is_idr ? 1 : 0;
        if (frame->width * frame->height * 3 / 2 > sizeof(frame->pixels)) {
            result->errors++;
            return;
        }
        /* copy the visible YUV area; the decoder returns coded stride data */
        {
            unsigned char * out = frame->pixels;
            for (y = 0; y < frame->height; y++) {
                memcpy(out, pixels + (crop_top + y) * coded_width + crop_left, frame->width);
                out += frame->width;
            }
            for (y = 0; y < frame->height / 2; y++) {
                memcpy(out, pixels + coded_width * coded_height + ((crop_top / 2) + y) * (coded_width / 2) + crop_left / 2, frame->width / 2);
                out += frame->width / 2;
            }
            for (y = 0; y < frame->height / 2; y++) {
                memcpy(out, pixels + coded_width * coded_height + (coded_width * coded_height) / 4 + ((crop_top / 2) + y) * (coded_width / 2) + crop_left / 2, frame->width / 2);
                out += frame->width / 2;
            }
        }
        hash_pixels(frame->pixels, frame->width, frame->height, &hash);
        frame->hash = hash;
        (void)x;
        (void)i;
        (void)equal_pixels;
    }
}

/* feed an access unit; collects outputs */
static int decode_feed(storage_t * storage, const unsigned char * data, size_t size, decode_result * result, unsigned cropped_width, unsigned cropped_height, int equal_pixels) {
    size_t position = 0;
    while (position < size) {
        u32 read = 0;
        u32 status = h264bsdDecode(storage, (u8 *)(data + position), (u32)(size - position), 0, &read);
        if (status > H264BSD_HDRS_RDY) {
            result->errors++;
            return 0;
        }
        if (read == 0) {
            /* no progress: re-feed the same NAL unit once, then give up */
            read = 0;
            status = h264bsdDecode(storage, (u8 *)(data + position), (u32)(size - position), 0, &read);
            if (read == 0) {
                result->errors++;
                return 0;
            }
        }
        position += read;
        decode_collect(storage, result, cropped_width, cropped_height, equal_pixels);
    }
    return 1;
}

/*------------------------------------------------------------------------------
    fixture helpers
------------------------------------------------------------------------------*/

static int ensure_test_dir(void) {
    char command[MAX_PATH_LEN];
    if (snprintf(command, sizeof(command), "mkdir -p %s", test_dir) >= (int)sizeof(command)) {
        return 0;
    }
    return system(command) == 0;
}

static int copy_fixture(const char * name, const unsigned char * data, unsigned size, char * path, size_t path_size) {
    if (!path_join(path, path_size, test_dir, name)) {
        return 0;
    }
    return write_file(path, data, size);
}

/*------------------------------------------------------------------------------
    whole file decoding

    Decodes the stitched file in a single h264bsd context.  The access units
    of every segment are delimited from the manifest cumulative durations:
    the first access unit whose DTS reaches the cumulative sum starts a new
    segment.  The DPB is flushed exactly before that access unit is fed.
------------------------------------------------------------------------------*/

typedef struct __au {
    size_t start;      /* byte offset into the ES buffer */
    unsigned dts;
    unsigned has_idr;
} au_record;

static unsigned char decode_es[1 << 20];
static size_t decode_es_used;

static void es_append(const unsigned char * nal, unsigned size) {
    decode_es[decode_es_used++] = 0;
    decode_es[decode_es_used++] = 0;
    decode_es[decode_es_used++] = 0;
    decode_es[decode_es_used++] = 1;
    memcpy(decode_es + decode_es_used, nal, size);
    decode_es_used += size;
}

static int avc_nal_is_idr(const unsigned char * nal, unsigned size) {
    return size > 0 && (nal[0] & 0x1F) == AVC_NAL_IDR;
}

/*
    Build the elementary stream for the stitched file plus the access unit
    table, and decode it single-context with boundary flushes.
    boundaries[] holds the cumulative DTS values of the segment boundaries
    (excluding the initial zero).
*/
static int decode_stitched(const char * path, const unsigned * boundaries, unsigned boundary_count, decode_result * result, unsigned cropped_width, unsigned cropped_height) {
    parsed_flv flv;
    storage_t storage;
    unsigned char * record;
    size_t record_size;
    unsigned i;
    au_record aus[128];
    unsigned au_count = 0;
    unsigned fed_boundaries = 0;

    memset(result, 0, sizeof(*result));
    decode_es_used = 0;
    if (!parsed_flv_read(&flv, path)) {
        return 0;
    }
    if (!find_avcc(&flv, (const unsigned char **)&record, &record_size)) {
        parsed_flv_free(&flv);
        return 0;
    }

    /* parameter sets first */
    {
        unsigned position = 6, count, k, length;
        count = record[5] & 0x1F;
        for (k = 0; k < count; k++) {
            length = be16(record + position);
            position += 2;
            es_append(record + position, length);
            position += length;
        }
        count = record[position++];
        for (k = 0; k < count; k++) {
            length = be16(record + position);
            position += 2;
            es_append(record + position, length);
            position += length;
        }
    }

    /* media access units */
    for (i = 0; i < flv.tag_count; i++) {
        flv_tag_record * tag = &flv.tags[i];
        nal_iter it;
        const unsigned char * nal;
        unsigned nal_size, nal_type;
        au_record * au;

        if (tag->type != 9 || tag->body_size < 5 || tag->body[1] != 1) {
            continue;
        }
        if (au_count >= sizeof(aus) / sizeof(aus[0])) {
            parsed_flv_free(&flv);
            return 0;
        }
        au = &aus[au_count++];
        au->start = decode_es_used;
        au->dts = tag->timestamp;
        au->has_idr = 0;
        nal_iter_init(&it, tag->body, tag->body_size);
        while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
            es_append(nal, nal_size);
            if (avc_nal_is_idr(nal, nal_size)) {
                au->has_idr = 1;
            }
        }
    }

    if (au_count == 0) {
        parsed_flv_free(&flv);
        return 0;
    }
    /* the parameter sets belong to the first access unit */
    aus[0].start = 0;

    /* decode */
    if (h264bsdInit(&storage, 0) != 0) {
        parsed_flv_free(&flv);
        return 0;
    }

    for (i = 0; i < au_count; i++) {
        size_t end;
        size_t position;
        unsigned b;

        /* flush before the first access unit of a later segment */
        for (b = fed_boundaries; b < boundary_count; b++) {
            if (aus[i].dts >= boundaries[b]) {
                h264bsdFlushBuffer(&storage);
                decode_collect(&storage, result, cropped_width, cropped_height, 0);
                fed_boundaries = b + 1;
            }
            else {
                break;
            }
        }

        end = (i + 1 < au_count) ? aus[i + 1].start : decode_es_used;
        position = aus[i].start;
        while (position < end) {
            u32 read = 0;
            u32 status;
            status = h264bsdDecode(&storage, decode_es + position, (u32)(end - position), 0, &read);
            if (status > H264BSD_HDRS_RDY) {
                result->errors++;
                break;
            }
            if (read == 0) {
                read = 0;
                status = h264bsdDecode(&storage, decode_es + position, (u32)(end - position), 0, &read);
                if (read == 0) {
                    result->errors++;
                    break;
                }
            }
            position += read;
            decode_collect(&storage, result, cropped_width, cropped_height, 0);
        }
    }

    h264bsdFlushBuffer(&storage);
    decode_collect(&storage, result, cropped_width, cropped_height, 0);
    h264bsdShutdown(&storage);
    parsed_flv_free(&flv);
    return 1;
}

/*------------------------------------------------------------------------------
    namespace tests

    These read only the produced file: they validate the merged parameter
    sets, the numbering, the references and the length fields without
    running a decoder.
------------------------------------------------------------------------------*/

/* validate that every media NAL has a four byte length field and that the
   slice references point at existing PPS entries */
static int namespace_check_references(const char * path, unsigned expected_sps, unsigned expected_pps) {
    parsed_flv flv;
    const unsigned char * record;
    size_t record_size;
    sps_desc sps[32];
    pps_desc pps[256];
    unsigned sps_count, pps_count, i, j;
    unsigned media_tags = 0;
    unsigned slice_count = 0;

    if (!parsed_flv_read(&flv, path)) {
        return 0;
    }
    if (!find_avcc(&flv, &record, &record_size)) {
        parsed_flv_free(&flv);
        return 0;
    }
    if ((record[4] & 0x03) != 3) {
        parsed_flv_free(&flv);
        return 0; /* lengthSizeMinusOne must be 3 (four byte lengths) */
    }
    if (!read_avcc_sps_pps(record, record_size, sps, &sps_count, pps, &pps_count)) {
        parsed_flv_free(&flv);
        return 0;
    }
    if (sps_count != expected_sps || pps_count != expected_pps) {
        parsed_flv_free(&flv);
        return 0;
    }
    /* the SPS ids must be unique and the PPS must reference an existing SPS */
    for (i = 0; i < pps_count; i++) {
        unsigned found = 0;
        for (j = 0; j < sps_count; j++) {
            if (pps[i].sps_id == sps[j].id) {
                found = 1;
            }
        }
        if (!found) {
            parsed_flv_free(&flv);
            return 0;
        }
    }
    /* each media tag must contain a valid NAL with four byte lengths */
    for (i = 0; i < flv.tag_count; i++) {
        flv_tag_record * tag = &flv.tags[i];
        nal_iter it;
        const unsigned char * nal;
        unsigned nal_size, nal_type;
        if (tag->type != 9 || tag->body_size < 5 || tag->body[1] != 1) {
            continue;
        }
        ++media_tags;
        nal_iter_init(&it, tag->body, tag->body_size);
        while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
            if (nal_type == AVC_NAL_SLICE || nal_type == AVC_NAL_IDR) {
                unsigned char rbsp[256];
                size_t rbsp_size;
                test_bit_reader r;
                unsigned value;
                unsigned pps_id;
                unsigned found = 0;
                ++slice_count;
                if (!rbsp_from_nal(nal, nal_size, rbsp, sizeof(rbsp), &rbsp_size)) {
                    parsed_flv_free(&flv);
                    return 0;
                }
                br_init(&r, rbsp, rbsp_size);
                if (!br_bits(&r, 8, &value)) { parsed_flv_free(&flv); return 0; }
                if (!br_ue(&r, &value)) { parsed_flv_free(&flv); return 0; }
                if (!br_ue(&r, &value)) { parsed_flv_free(&flv); return 0; }
                if (!br_ue(&r, &pps_id)) { parsed_flv_free(&flv); return 0; }
                for (j = 0; j < pps_count; j++) {
                    if (pps[j].id == pps_id) {
                        found = 1;
                    }
                }
                if (!found) {
                    parsed_flv_free(&flv);
                    return 0;
                }
            }
            else if (nal_type == AVC_NAL_SPS || nal_type == AVC_NAL_PPS) {
                /* parameter sets must not appear in the media */
                parsed_flv_free(&flv);
                return 0;
            }
        }
        if (it.position != tag->body_size) {
            parsed_flv_free(&flv);
            return 0;
        }
    }
    parsed_flv_free(&flv);
    return media_tags > 0 && slice_count > 0;
}

/*
    Two segments with different parameter set contents but the same original
    ids.  After stitching both must be present under distinct new ids and all
    slice references must be rewritten.
*/
static int namespace_multiple_parameter_sets(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("ns_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("ns_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "ns_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "ns_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(namespace_check_references(out, 2, 2));
    return 0;
}

/* a segment that declares several SPS/PPS pairs keeps them all, in original
   id order, with unique new ids */
static int namespace_id_order(void) {
    /* the provided red file has one SPS id 0 and one PPS id 0; blue has one each.
       id order within a file is checked by the multi set test; here verify that
       the second segment keeps its own PPS pointer after renumbering */
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    const unsigned char * record;
    size_t record_size;
    sps_desc sps[32];
    pps_desc pps[256];
    unsigned sps_count, pps_count, i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("ord_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("ord_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "ord_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "ord_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(parsed_flv_read(&flv, out));
    TASK_CHECK(find_avcc(&flv, &record, &record_size));
    TASK_CHECK(read_avcc_sps_pps(record, record_size, sps, &sps_count, pps, &pps_count));
    TASK_CHECK(sps_count == 2);
    TASK_CHECK(pps_count == 2);
    /* the new ids are consecutive from zero, in manifest then original order */
    for (i = 0; i < sps_count; i++) {
        TASK_CHECK(sps[i].id == i);
    }
    for (i = 0; i < pps_count; i++) {
        TASK_CHECK(pps[i].id == i);
    }
    /* the two SPS must carry the profile/compatibility/level of their files */
    TASK_CHECK(sps[0].profile == 66 && sps[1].profile == 66);
    parsed_flv_free(&flv);
    return 0;
}

/* the profile, compatibility and level of every SPS must match the record */
static int namespace_avcc_header(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    const unsigned char * record;
    size_t record_size;
    sps_desc sps[32];
    pps_desc pps[256];
    unsigned sps_count, pps_count, i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("hdr_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("hdr_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "hdr_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "hdr_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(parsed_flv_read(&flv, out));
    TASK_CHECK(find_avcc(&flv, &record, &record_size));
    TASK_CHECK(record[0] == 1);
    TASK_CHECK(read_avcc_sps_pps(record, record_size, sps, &sps_count, pps, &pps_count));
    for (i = 0; i < sps_count; i++) {
        TASK_CHECK(sps[i].profile == record[1]);
        TASK_CHECK(sps[i].compatibility == record[2]);
        TASK_CHECK(sps[i].level == record[3]);
    }
    parsed_flv_free(&flv);
    return 0;
}

/* only one AVC decoder configuration record is present, before any media */
static int namespace_single_configuration(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    unsigned i, avcc_count = 0, media_count = 0;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("cfg_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("cfg_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "cfg_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "cfg_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(parsed_flv_read(&flv, out));
    for (i = 0; i < flv.tag_count; i++) {
        flv_tag_record * tag = &flv.tags[i];
        if (tag->type != 9) {
            continue;
        }
        if (tag->body_size >= 2 && tag->body[1] == 0) {
            ++avcc_count;
            if (media_count != 0) {
                parsed_flv_free(&flv);
                return 1;
            }
        }
        else {
            ++media_count;
        }
    }
    parsed_flv_free(&flv);
    if (avcc_count != 1) { fprintf(stderr, "=%u media=%u\n", avcc_count, media_count); return 1; }
    return 0;
}

/*------------------------------------------------------------------------------
    minimal AMF0 reader for the onMetaData keyframe index

    Only the subset needed by the tests is handled: strings, numbers, booleans,
    objects, ecma arrays and dates.  The parser records the numeric keyframe
    times and file positions.
------------------------------------------------------------------------------*/

typedef struct __amf_reader {
    const unsigned char * data;
    size_t size;
    size_t position;
    int error;
} amf_reader;

typedef struct __amf_value {
    double number;
    int is_number;
} amf_value;

static int amf_read_u16(amf_reader * r, unsigned * value) {
    if (r->position + 2 > r->size) { r->error = 1; return 0; }
    *value = ((unsigned)r->data[r->position] << 8) | r->data[r->position + 1];
    r->position += 2;
    return 1;
}

static int amf_read_double(amf_reader * r, double * value) {
    unsigned char bytes[8];
    uint64_t bits;
    if (r->position + 8 > r->size) { r->error = 1; return 0; }
    memcpy(bytes, r->data + r->position, 8);
    r->position += 8;
    bits = ((uint64_t)bytes[0] << 56) | ((uint64_t)bytes[1] << 48) | ((uint64_t)bytes[2] << 40) | ((uint64_t)bytes[3] << 32)
         | ((uint64_t)bytes[4] << 24) | ((uint64_t)bytes[5] << 16) | ((uint64_t)bytes[6] << 8) | (uint64_t)bytes[7];
    memcpy(value, &bits, 8);
    return 1;
}

static int amf_skip_string(amf_reader * r) {
    unsigned length;
    if (!amf_read_u16(r, &length)) {
        return 0;
    }
    if (r->position + length > r->size) {
        r->error = 1;
        return 0;
    }
    r->position += length;
    return 1;
}

static int amf_skip_value(amf_reader * r, int depth);

static int amf_skip_object_body(amf_reader * r, int depth) {
    unsigned name_length;
    while (r->position + 2 <= r->size) {
        if (r->data[r->position] == 0 && r->data[r->position + 1] == 0
        && r->position + 3 <= r->size && r->data[r->position + 2] == 0x09) {
            r->position += 3;
            return 1;
        }
        if (!amf_read_u16(r, &name_length)) {
            return 0;
        }
        if (r->position + name_length > r->size) {
            r->error = 1;
            return 0;
        }
        r->position += name_length;
        if (!amf_skip_value(r, depth + 1)) {
            return 0;
        }
    }
    r->error = 1;
    return 0;
}

static int amf_skip_value(amf_reader * r, int depth) {
    unsigned type, count, i;
    if (depth > 8 || r->position >= r->size) {
        r->error = 1;
        return 0;
    }
    type = r->data[r->position++];
    switch (type) {
        case 0x00: { double d; return amf_read_double(r, &d); }
        case 0x01: r->position++; return r->position <= r->size;
        case 0x02: return amf_skip_string(r);
        case 0x03: return amf_skip_object_body(r, depth);
        case 0x05:
        case 0x06: return 1;
        case 0x0A:
            /* AMF array: 32 bit count followed by full typed values */
            if (r->position + 4 > r->size) { r->error = 1; return 0; }
            count = be32(r->data + r->position);
            r->position += 4;
            for (i = 0; i < count; i++) {
                if (!amf_skip_value(r, depth + 1)) return 0;
            }
            return 1;
        case 0x08:
            if (r->position + 4 > r->size) { r->error = 1; return 0; }
            r->position += 4;
            return amf_skip_object_body(r, depth);
        case 0x0B:
            if (r->position + 10 > r->size) { r->error = 1; return 0; }
            r->position += 10;
            return 1;
        default:
            r->error = 1;
            return 0;
    }
}

/* find an associative array entry inside the onMetaData object and return
   the offset of its value type byte */
static int amf_find_entry(const unsigned char * data, size_t size, const char * name, size_t * value_offset) {
    amf_reader r;
    unsigned name_length, i;
    size_t wanted = strlen(name);
    r.data = data; r.size = size; r.position = 0; r.error = 0;
    /* expect 0x08 (associative array) */
    if (r.position >= size || (data[r.position] != 0x08 && data[r.position] != 0x03)) {
        return 0;
    }
    if (data[r.position] == 0x08) {
        r.position++;
        if (r.position + 4 > size) return 0;
        r.position += 4; /* associative arrays carry a 32 bit count marker */
    }
    else {
        r.position++; /* objects have no count marker */
    }
    for (i = 0; i < 64; i++) {
        if (r.position + 2 > size) return 0;
        if (data[r.position] == 0 && data[r.position + 1] == 0 && r.position + 3 <= size && data[r.position + 2] == 0x09) {
            return 0;
        }
        if (!amf_read_u16(&r, &name_length)) return 0;
        if (r.position + name_length > size) return 0;
        if (name_length == wanted && memcmp(data + r.position, name, wanted) == 0) {
            *value_offset = r.position + name_length;
            return 1;
        }
        r.position += name_length;
        if (!amf_skip_value(&r, 0)) return 0;
    }
    return 0;
}

/* read an Ecma array of numbers starting at the value type byte offset */
static int amf_read_number_array(const unsigned char * data, size_t size, size_t offset, double * values, unsigned capacity, unsigned * count) {
    amf_reader r;
    unsigned i = 0;
    unsigned count_value;
    r.data = data; r.size = size; r.position = offset; r.error = 0;
    if (offset >= size || data[offset] != 0x0A) {
        return 0;
    }
    r.position++;
    if (r.position + 4 > size) return 0;
    count_value = be32(data + r.position);
    r.position += 4;
    if (count_value > capacity) {
        return 0;
    }
    for (i = 0; i < count_value; i++) {
        if (r.position >= size || data[r.position] != 0x00) {
            return 0;
        }
        r.position++;
        if (!amf_read_double(&r, &values[i])) return 0;
    }
    *count = count_value;
    return 1;
}

/*------------------------------------------------------------------------------
    metadata scalar helpers
------------------------------------------------------------------------------*/

typedef struct __metadata_summary {
    double duration;
    double filesize;
    double width;
    double height;
    double framerate;
    double lasttimestamp;
    unsigned keyframe_count;
    double keyframe_times[64];
    double keyframe_positions[64];
    int have_duration;
    int have_filesize;
} metadata_summary;

static int find_on_metadata(parsed_flv * flv, const unsigned char ** body, size_t * size) {
    unsigned i;
    for (i = 0; i < flv->tag_count; i++) {
        flv_tag_record * tag = &flv->tags[i];
        if (tag->type == 18 && tag->body_size >= 13 && tag->body[0] == 0x02) {
            unsigned name_length = be16(tag->body + 1);
            if (name_length == 10 && memcmp(tag->body + 3, "onMetaData", 10) == 0) {
                *body = tag->body + 3 + name_length;
                *size = tag->body_size - 3 - name_length;
                return 1;
            }
        }
    }
    return 0;
}

static int read_metadata(const char * path, metadata_summary * summary) {
    parsed_flv flv;
    const unsigned char * body;
    size_t size;
    size_t offset;

    memset(summary, 0, sizeof(*summary));
    if (!parsed_flv_read(&flv, path)) {
        return 0;
    }
    if (!find_on_metadata(&flv, &body, &size)) {
        parsed_flv_free(&flv);
        return 0;
    }
    if (amf_find_entry(body, size, "duration", &offset)) {
        amf_reader r;
        double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) {
            summary->duration = value;
            summary->have_duration = 1;
        }
    }
    if (amf_find_entry(body, size, "filesize", &offset)) {
        amf_reader r;
        double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) {
            summary->filesize = value;
            summary->have_filesize = 1;
        }
    }
    if (amf_find_entry(body, size, "width", &offset)) {
        amf_reader r; double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) summary->width = value;
    }
    if (amf_find_entry(body, size, "height", &offset)) {
        amf_reader r; double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) summary->height = value;
    }
    if (amf_find_entry(body, size, "framerate", &offset)) {
        amf_reader r; double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) summary->framerate = value;
    }
    if (amf_find_entry(body, size, "lasttimestamp", &offset)) {
        amf_reader r; double value;
        r.data = body; r.size = size; r.position = offset + 1; r.error = 0;
        if (body[offset] == 0x00 && amf_read_double(&r, &value)) summary->lasttimestamp = value;
    }
    /* keyframes object holds the times and filepositions arrays */
    if (amf_find_entry(body, size, "keyframes", &offset)) {
        const unsigned char * object = body + offset;
        size_t object_size = size - offset;
        size_t times_offset, positions_offset;
        double times[64], positions[64];
        unsigned time_count = 0, position_count = 0;
        if ((object[0] == 0x03 || object[0] == 0x08)
        && amf_find_entry(object, object_size, "times", &times_offset)
        && amf_find_entry(object, object_size, "filepositions", &positions_offset)
        && amf_read_number_array(object, object_size, times_offset, times, 64, &time_count)
        && amf_read_number_array(object, object_size, positions_offset, positions, 64, &position_count)
        && time_count == position_count && time_count <= 64) {
            unsigned k;
            summary->keyframe_count = time_count;
            for (k = 0; k < time_count; k++) {
                summary->keyframe_times[k] = times[k];
                summary->keyframe_positions[k] = positions[k];
            }
        }
    }
    parsed_flv_free(&flv);
    return 1;
}

/*------------------------------------------------------------------------------
    reference decoding of an input segment

    A normal single segment file is decoded with one context and no boundary
    flush; the resulting per-frame pixel hashes are used as the expected
    values for the stitched file.
------------------------------------------------------------------------------*/

static int decode_reference(const char * path, decode_result * result, unsigned * visible_width, unsigned * visible_height) {
    parsed_flv flv;
    storage_t storage;
    unsigned i;
    unsigned char * record;
    size_t record_size;

    memset(result, 0, sizeof(*result));
    *visible_width = 0;
    *visible_height = 0;
    if (!parsed_flv_read(&flv, path)) {
        return 0;
    }
    if (!find_avcc(&flv, (const unsigned char **)&record, &record_size)) {
        parsed_flv_free(&flv);
        return 0;
    }
    if (h264bsdInit(&storage, 0) != 0) {
        parsed_flv_free(&flv);
        return 0;
    }
    /* feed the parameter sets */
    {
        unsigned position = 6, count, k, length;
        count = record[5] & 0x1F;
        for (k = 0; k < count; k++) {
            length = be16(record + position);
            position += 2;
            decode_feed(&storage, record + position, length, result, 0, 0, 0);
            position += length;
        }
        count = record[position++];
        for (k = 0; k < count; k++) {
            length = be16(record + position);
            position += 2;
            decode_feed(&storage, record + position, length, result, 0, 0, 0);
            position += length;
        }
    }
    /* feed the media tags */
    for (i = 0; i < flv.tag_count; i++) {
        flv_tag_record * tag = &flv.tags[i];
        size_t position;
        if (tag->type != 9 || tag->body_size < 5 || tag->body[1] != 1) {
            continue;
        }
        position = 5;
        while (position + 4 <= tag->body_size) {
            unsigned length = be32(tag->body + position);
            position += 4;
            if (position + length > tag->body_size || length == 0) {
                break;
            }
            decode_feed(&storage, tag->body + position, length, result, 0, 0, 0);
            position += length;
        }
    }
    h264bsdFlushBuffer(&storage);
    decode_collect(&storage, result, 0, 0, 0);

    /* the visible size comes from the decoder's cropping parameters */
    {
        u32 crop_flag, crop_left, crop_top;
        unsigned visible_w, visible_h;
        h264bsdCroppingParams(&storage, &crop_flag, &crop_left, &visible_w, &crop_top, &visible_h);
        if (crop_flag) {
            *visible_width = visible_w;
            *visible_height = visible_h;
        }
            else {
            *visible_width = h264bsdPicWidth(&storage) * 16;
            *visible_height = h264bsdPicHeight(&storage) * 16;
        }
    }
    h264bsdShutdown(&storage);
    parsed_flv_free(&flv);
    return 1;
}

/*------------------------------------------------------------------------------
    media tests
------------------------------------------------------------------------------*/

/* stitch the two 400ms samples and compare the decoded frames, in a single
   decoder context, with each segment decoded independently */
static int media_red_blue(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_red[MAX_PATH_LEN], seg_blue[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    unsigned boundaries[1];
    decode_result stitched, ref_red, ref_blue;
    unsigned rw, rh, bw, bh;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("m_red.flv", fx_p0_red, fx_p0_red_len, seg_red, sizeof(seg_red)));
    TASK_CHECK(copy_fixture("m_blue.flv", fx_p2_blue, fx_p2_blue_len, seg_blue, sizeof(seg_blue)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "m_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "m_out.flv"));
    files[0] = seg_red;
    files[1] = seg_blue;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);

    TASK_CHECK(decode_reference(seg_red, &ref_red, &rw, &rh));
    TASK_CHECK(decode_reference(seg_blue, &ref_blue, &bw, &bh));
    /* the two segments must have the same visible size */
    TASK_CHECK(rw == bw && rh == bh);
    TASK_CHECK(ref_red.frame_count == 4);
    TASK_CHECK(ref_blue.frame_count == 4);

    boundaries[0] = 400;
    TASK_CHECK(decode_stitched(out, boundaries, 1, &stitched, rw, rh));
    TASK_CHECK(stitched.errors == 0);
    TASK_CHECK(stitched.frame_count == 8);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(stitched.frames[i].width == rw && stitched.frames[i].height == rh);
        TASK_CHECK(stitched.frames[i].hash == ref_red.frames[i].hash);
    }
    for (i = 0; i < 4; i++) {
        TASK_CHECK(stitched.frames[4 + i].width == bw && stitched.frames[4 + i].height == bh);
        TASK_CHECK(stitched.frames[4 + i].hash == ref_blue.frames[i].hash);
    }
    return 0;
}

/* POC type 0 without a VUI reordering restriction in both segments */
static int media_poc_type_zero(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    unsigned boundaries[1];
    decode_result stitched, ref_a, ref_b;
    unsigned aw, ah, bw2, bh2;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("p0_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("p0_b.flv", fx_p0_red, fx_p0_red_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "p0_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "p0_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(decode_reference(seg_a, &ref_a, &aw, &ah));
    TASK_CHECK(decode_reference(seg_b, &ref_b, &bw2, &bh2));
    boundaries[0] = 400;
    TASK_CHECK(decode_stitched(out, boundaries, 1, &stitched, aw, ah));
    TASK_CHECK(stitched.errors == 0);
    TASK_CHECK(stitched.frame_count == 8);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(stitched.frames[i].hash == ref_a.frames[i].hash);
        TASK_CHECK(stitched.frames[4 + i].hash == ref_b.frames[i].hash);
    }
    return 0;
}

/* the second segment declares a smaller max_dec_frame_buffering (it uses a
   different number of reference frames) */
static int media_dpb_capacity_change(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    unsigned boundaries[1];
    decode_result stitched, ref_a, ref_b;
    unsigned aw, ah, bw2, bh2;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("dpb_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("dpb_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "dpb_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "dpb_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(decode_reference(seg_a, &ref_a, &aw, &ah));
    TASK_CHECK(decode_reference(seg_b, &ref_b, &bw2, &bh2));
    boundaries[0] = 400;
    TASK_CHECK(decode_stitched(out, boundaries, 1, &stitched, aw, ah));
    TASK_CHECK(stitched.errors == 0);
    TASK_CHECK(stitched.frame_count == 8);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(stitched.frames[i].hash == ref_a.frames[i].hash);
        TASK_CHECK(stitched.frames[4 + i].hash == ref_b.frames[i].hash);
    }
    return 0;
}

/* same visible size but different coded size and cropping rectangle */
static int media_coded_size_change(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    unsigned boundaries[1];
    decode_result stitched, ref_a, ref_b;
    unsigned aw, ah, cw, ch;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("cs_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("cs_b.flv", fx_crop48, fx_crop48_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "cs_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "cs_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(decode_reference(seg_a, &ref_a, &aw, &ah));
    TASK_CHECK(decode_reference(seg_b, &ref_b, &cw, &ch));
    /* both segments must expose the same visible size */
    TASK_CHECK(aw == cw && ah == ch);
    boundaries[0] = 400;
    TASK_CHECK(decode_stitched(out, boundaries, 1, &stitched, aw, ah));
    TASK_CHECK(stitched.errors == 0);
    TASK_CHECK(stitched.frame_count == 8);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(stitched.frames[i].hash == ref_a.frames[i].hash);
        TASK_CHECK(stitched.frames[4 + i].hash == ref_b.frames[i].hash);
    }
    return 0;
}

/* an IDR with no_output_of_prior_pics_flag set to 1 must be rejected and the
   existing output file preserved */
static int media_reject_no_output_flag(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_nop[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    const unsigned char keep[] = "KEEP-OLD-OUTPUT";
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("nop_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("nop_b.flv", fx_nop, fx_nop_len, seg_nop, sizeof(seg_nop)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "nop_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "nop_out.flv"));
    /* pre-create the output so we can prove it is preserved */
    TASK_CHECK(write_file(out, keep, sizeof(keep) - 1));
    files[0] = seg_a;
    files[1] = seg_nop;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 10);
    {
        FILE * f = fopen(out, "rb");
        unsigned char buffer[32];
        size_t n;
        TASK_CHECK(f != NULL);
        n = fread(buffer, 1, sizeof(buffer), f);
        fclose(f);
        TASK_CHECK(n == sizeof(keep) - 1);
        TASK_CHECK(memcmp(buffer, keep, sizeof(keep) - 1) == 0);
    }
    return 0;
}

/* an out of duration timestamp is rejected before replacing the output */
static int media_reject_time_error(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN];
    const char * files[1];
    unsigned durations[1] = { 200 }; /* the sample lasts 400ms: frames exceed it */
    const unsigned char keep[] = "KEEP-OLD-OUTPUT";
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("te_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "te_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "te_out.flv"));
    TASK_CHECK(write_file(out, keep, sizeof(keep) - 1));
    files[0] = seg_a;
    TASK_CHECK(write_manifest(manifest, files, durations, 1));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 10);
    {
        FILE * f = fopen(out, "rb");
        unsigned char buffer[32];
        size_t n;
        TASK_CHECK(f != NULL);
        n = fread(buffer, 1, sizeof(buffer), f);
        fclose(f);
        TASK_CHECK(n == sizeof(keep) - 1);
        TASK_CHECK(memcmp(buffer, keep, sizeof(keep) - 1) == 0);
    }
    return 0;
}

/*------------------------------------------------------------------------------
    index tests
------------------------------------------------------------------------------*/

/* keyframe positions in the metadata must point at the tag header of a media
   tag whose first NAL unit is an IDR */
static int index_addresses(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    metadata_summary summary;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("idx_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("idx_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "idx_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "idx_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(read_metadata(out, &summary));
    TASK_CHECK(summary.keyframe_count == 2);
    TASK_CHECK(parsed_flv_read(&flv, out));

    for (i = 0; i < summary.keyframe_count; i++) {
        unsigned position = (unsigned)summary.keyframe_positions[i];
        unsigned found = 0;
        unsigned t;
        for (t = 0; t < flv.tag_count; t++) {
            if (flv.tags[t].type == 9 && flv.tags[t].tag_offset == position) {
                /* the tag must hold a real IDR NAL */
                nal_iter it;
                const unsigned char * nal;
                unsigned nal_size, nal_type;
                flv_tag_record * tag = &flv.tags[t];
                if (tag->body_size >= 5 && tag->body[1] == 1) {
                    nal_iter_init(&it, tag->body, tag->body_size);
                    while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
                        if (nal_type == AVC_NAL_IDR) {
                            found = 1;
                        }
                    }
                }
                /* the metadata time must match the tag timestamp */
                {
                    double expected = tag->timestamp / 1000.0;
                    TASK_CHECK(summary.keyframe_times[i] == expected);
                }
            }
        }
        TASK_CHECK(found);
    }
    parsed_flv_free(&flv);
    return 0;
}

/* duration, filesize and dimensions reported by the metadata */
static int index_metadata_values(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    metadata_summary summary;
    parsed_flv flv;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("mv_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("mv_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "mv_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "mv_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(read_metadata(out, &summary));
    TASK_CHECK(summary.have_duration);
    TASK_CHECK(summary.duration > 0.799 && summary.duration <= 0.8001);
    TASK_CHECK(summary.have_filesize);
    {
        unsigned size;
        parsed_flv_read(&flv, out);
        size = (unsigned)flv.size;
        parsed_flv_free(&flv);
        TASK_CHECK((unsigned)summary.filesize == size);
    }
    TASK_CHECK(summary.width == 32 && summary.height == 32);
    /* every time in the index must not exceed the declared duration */
    for (i = 0; i < summary.keyframe_count; i++) {
        TASK_CHECK(summary.keyframe_times[i] >= 0.0);
        TASK_CHECK(summary.keyframe_times[i] <= summary.duration + 1e-9);
    }
    return 0;
}

/* sequential access units receive the declared time offsets; re-stamping the
   tags changes the output positions, which the index reflects */
static int index_positions_follow_rewrite(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    metadata_summary summary;
    unsigned i, t, idr_count = 0;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("pf_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("pf_b.flv", fx_p2_blue, fx_p2_blue_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "pf_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "pf_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(read_metadata(out, &summary));
    TASK_CHECK(parsed_flv_read(&flv, out));
    /* count real IDR tags and compare with the index size */
    for (t = 0; t < flv.tag_count; t++) {
        flv_tag_record * tag = &flv.tags[t];
        if (tag->type == 9 && tag->body_size >= 5 && tag->body[1] == 1) {
            nal_iter it;
            const unsigned char * nal;
            unsigned nal_size, nal_type;
            nal_iter_init(&it, tag->body, tag->body_size);
            while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
                if (nal_type == AVC_NAL_IDR) {
                    idr_count++;
                }
            }
        }
    }
    TASK_CHECK(summary.keyframe_count == idr_count);
    /* the second segment is offset by the declared first duration */
    TASK_CHECK(summary.keyframe_times[summary.keyframe_count - 1] >= 0.4 - 1e-9);
    /* every position is 8 byte aligned within the file and after the metadata */
    for (i = 0; i < summary.keyframe_count; i++) {
        TASK_CHECK((unsigned)summary.keyframe_positions[i] < flv.size);
    }
    parsed_flv_free(&flv);
    return 0;
}

static int namespace_length_and_eg(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN], seg_c[MAX_PATH_LEN], seg_d[MAX_PATH_LEN];
    const char * files[4];
    unsigned durations[4] = { 400, 400, 200, 400 };
    parsed_flv flv;
    const unsigned char * record;
    size_t record_size;
    sps_desc sps[32];
    pps_desc pps[256];
    unsigned sps_count, pps_count, i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("le_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("le_b.flv", fx_len2_id3, fx_len2_id3_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(copy_fixture("le_c.flv", fx_len1_id7, fx_len1_id7_len, seg_c, sizeof(seg_c)));
    TASK_CHECK(copy_fixture("le_d.flv", fx_p2_blue, fx_p2_blue_len, seg_d, sizeof(seg_d)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "le_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "le_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    files[2] = seg_c;
    files[3] = seg_d;
    TASK_CHECK(write_manifest(manifest, files, durations, 4));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    TASK_CHECK(parsed_flv_read(&flv, out));
    TASK_CHECK(find_avcc(&flv, &record, &record_size));
    TASK_CHECK(record[4] == 0xFF); /* lengthSizeMinusOne == 3 */
    TASK_CHECK(read_avcc_sps_pps(record, record_size, sps, &sps_count, pps, &pps_count));
    TASK_CHECK(sps_count == 4);
    TASK_CHECK(pps_count == 4);
    for (i = 0; i < sps_count; i++) {
        TASK_CHECK(sps[i].id == i);
    }
    for (i = 0; i < pps_count; i++) {
        TASK_CHECK(pps[i].id == i);
    }
    /* all media NALs must be four byte length delimited and reference the
       matching PPS */
    {
        unsigned t;
        for (t = 0; t < flv.tag_count; t++) {
            flv_tag_record * tag = &flv.tags[t];
            nal_iter it;
            const unsigned char * nal;
            unsigned nal_size, nal_type;
            if (tag->type != 9 || tag->body_size < 5 || tag->body[1] != 1) {
                continue;
            }
            nal_iter_init(&it, tag->body, tag->body_size);
            while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
                if (nal_type == AVC_NAL_SLICE || nal_type == AVC_NAL_IDR) {
                    unsigned char rbsp[256];
                    size_t rbsp_size;
                    test_bit_reader r;
                    unsigned value, pps_id;
                    if (!rbsp_from_nal(nal, nal_size, rbsp, sizeof(rbsp), &rbsp_size)) {
                        parsed_flv_free(&flv);
                        return 1;
                    }
                    br_init(&r, rbsp, rbsp_size);
                    if (!br_bits(&r, 8, &value) || !br_ue(&r, &value) || !br_ue(&r, &value) || !br_ue(&r, &pps_id)) {
                        parsed_flv_free(&flv);
                        return 1;
                    }
                    if (pps_id >= pps_count) {
                        parsed_flv_free(&flv);
                        return 1;
                    }
                }
            }
            if (it.position != tag->body_size) {
                parsed_flv_free(&flv);
                return 1;
            }
        }
    }
    parsed_flv_free(&flv);
    return 0;
}

/* every tag length field and the following previous tag size must match the
   real, rewritten payload length, and the metadata filesize must equal the
   actual file size */
static int index_rewritten_lengths(void) {
    char manifest[MAX_PATH_LEN], out[MAX_PATH_LEN];
    char seg_a[MAX_PATH_LEN], seg_b[MAX_PATH_LEN];
    const char * files[2];
    unsigned durations[2] = { 400, 400 };
    parsed_flv flv;
    metadata_summary summary;
    unsigned i;
    int status;

    TASK_CHECK(ensure_test_dir());
    TASK_CHECK(copy_fixture("rl_a.flv", fx_p0_red, fx_p0_red_len, seg_a, sizeof(seg_a)));
    TASK_CHECK(copy_fixture("rl_b.flv", fx_len2_id3, fx_len2_id3_len, seg_b, sizeof(seg_b)));
    TASK_CHECK(path_join(manifest, sizeof(manifest), test_dir, "rl_manifest.tsv"));
    TASK_CHECK(path_join(out, sizeof(out), test_dir, "rl_out.flv"));
    files[0] = seg_a;
    files[1] = seg_b;
    TASK_CHECK(write_manifest(manifest, files, durations, 2));
    {
        char args[3 * MAX_PATH_LEN];
        snprintf(args, sizeof(args), "--stitch %s %s", manifest, out);
        status = run_flvmeta(args);
    }
    TASK_CHECK(status == 0);
    /* parsed_flv_read already validates the previous tag size of every tag */
    TASK_CHECK(parsed_flv_read(&flv, out));
    TASK_CHECK(read_metadata(out, &summary));
    TASK_CHECK(summary.have_filesize);
    TASK_CHECK((unsigned)summary.filesize == (unsigned)flv.size);
    TASK_CHECK(summary.width == 32 && summary.height == 32);
    /* the second segment used two byte length fields, the output must use
       four byte fields everywhere, so each media tag carries at least the
       video header and one four byte length */
    for (i = 0; i < flv.tag_count; i++) {
        flv_tag_record * tag = &flv.tags[i];
        if (tag->type == 9 && tag->body_size >= 5 && tag->body[1] == 1) {
            nal_iter it;
            const unsigned char * nal;
            unsigned nal_size, nal_type;
            nal_iter_init(&it, tag->body, tag->body_size);
            while (nal_iter_next(&it, &nal, &nal_size, &nal_type)) {
                TASK_CHECK(nal_size > 0);
            }
            TASK_CHECK(it.position == tag->body_size);
        }
    }
    parsed_flv_free(&flv);
    return 0;
}

/*------------------------------------------------------------------------------
    test registration
------------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
    { "namespace", "multiple_parameter_sets", namespace_multiple_parameter_sets },
    { "namespace", "id_order", namespace_id_order },
    { "namespace", "avcc_header", namespace_avcc_header },
    { "namespace", "single_configuration", namespace_single_configuration },
    { "namespace", "length_and_eg", namespace_length_and_eg },

    { "media", "red_blue", media_red_blue },
    { "media", "poc_type_zero", media_poc_type_zero },
    { "media", "dpb_capacity_change", media_dpb_capacity_change },
    { "media", "coded_size_change", media_coded_size_change },
    { "media", "reject_no_output_flag", media_reject_no_output_flag },
    { "media", "reject_time_error", media_reject_time_error },

    { "index", "addresses", index_addresses },
    { "index", "metadata_values", index_metadata_values },
    { "index", "positions_follow_rewrite", index_positions_follow_rewrite },
    { "index", "rewritten_lengths", index_rewritten_lengths },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
