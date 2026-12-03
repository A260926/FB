/*
    FLVMeta - FLV Metadata Editor

    Copyright (C) 2007-2026 Marc Noirot <marc.noirot AT gmail.com>

    This file is part of FLVMeta.

    FLVMeta is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    FLVMeta is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with FLVMeta; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
*/
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flvmeta.h"
#include "flv.h"
#include "amf.h"
#include "h264.h"
#include "stitch.h"
#include "util.h"

/* ------------------------------------------------------------------ */
/* Data structures                                                    */
/* ------------------------------------------------------------------ */

typedef struct __stitch_sps {
    uint32 orig_id;
    uint32 new_id;
    byte * nal;
    size_t nal_size;
    h264_sps_info info;
} stitch_sps;

typedef struct __stitch_pps {
    uint32 orig_id;
    uint32 new_id;
    uint32 orig_sps_id;
    uint32 new_sps_id;
    byte * nal;
    size_t nal_size;
} stitch_pps;

typedef struct __nal_plan {
    size_t data_offset;   /* NAL data offset inside the source tag body */
    uint32 src_length;    /* source NAL length */
    uint32 new_length;    /* rewritten NAL length */
    uint8 nal_type;
    uint8 is_vcl;
    uint32 orig_pps_id;   /* valid for VCL NAL units */
} nal_plan;

typedef struct __tag_plan {
    file_offset_t body_offset;
    uint32 src_body_length;
    uint32 new_body_length;
    uint32 src_dts;
    uint32 new_dts;
    sint32 cts;
    uint8 frame_type;
    uint8 has_idr;
    nal_plan * nals;
    size_t nal_count;
    file_offset_t output_offset; /* tag header offset in the output file */
} tag_plan;

typedef struct __segment {
    char * path;
    uint32 duration_ms;
    uint32 base_dts;
    uint32 first_dts;
    uint32 nal_length_size;
    stitch_sps * sps;
    size_t sps_count;
    stitch_pps * pps;
    size_t pps_count;
    tag_plan * tags;
    size_t tag_count;
    uint32 visible_width;
    uint32 visible_height;
    uint8 profile;
    uint8 compatibility;
    uint8 level;
} segment;

typedef struct __index_entry {
    uint32 dts;
    file_offset_t offset;
} index_entry;

typedef struct __stitch_job {
    segment * segments;
    size_t segment_count;
    uint32 next_sps_id;
    uint32 next_pps_id;
    uint32 total_duration_ms;
    index_entry * index;
    size_t index_count;
    size_t avcc_length;
    uint32 biggest_body;
    uint32 biggest_new_body;
    uint32 media_tag_count;
} stitch_job;

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static int failf(const char * fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "flvmeta: ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    return ERROR_STITCH;
}

static uint32 read_be32(const byte * p) {
    return ((uint32)p[0] << 24) | ((uint32)p[1] << 16)
         | ((uint32)p[2] << 8) | (uint32)p[3];
}

static sint32 read_signed_be24(const byte * p) {
    uint32 v = ((uint32)p[0] << 16) | ((uint32)p[1] << 8) | (uint32)p[2];
    if (v & 0x800000U) {
        v |= 0xFF000000U;
    }
    return (sint32)v;
}

static void write_be24(byte * p, uint32 v) {
    p[0] = (byte)((v >> 16) & 0xFF);
    p[1] = (byte)((v >> 8) & 0xFF);
    p[2] = (byte)(v & 0xFF);
}

static void write_signed_be24(byte * p, sint32 v) {
    write_be24(p, (uint32)v & 0xFFFFFFU);
}

static void free_job(stitch_job * job) {
    size_t i, j;

    if (job == NULL) {
        return;
    }
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        free(seg->path);
        for (j = 0; j < seg->sps_count; j++) {
            free(seg->sps[j].nal);
        }
        for (j = 0; j < seg->pps_count; j++) {
            free(seg->pps[j].nal);
        }
        free(seg->sps);
        free(seg->pps);
        for (j = 0; j < seg->tag_count; j++) {
            free(seg->tags[j].nals);
        }
        free(seg->tags);
    }
    free(job->segments);
    free(job->index);
}

static int append_buffer(void ** array, size_t * count, size_t elem_size,
                         void * elem) {
    void * grown;
    grown = realloc(*array, (*count + 1) * elem_size);
    if (grown == NULL) {
        return -1;
    }
    *array = grown;
    memcpy((byte *)grown + *count * elem_size, elem, elem_size);
    (*count)++;
    return 0;
}

static stitch_sps * find_sps(segment * seg, uint32 orig_id) {
    size_t i;
    for (i = 0; i < seg->sps_count; i++) {
        if (seg->sps[i].orig_id == orig_id) {
            return &seg->sps[i];
        }
    }
    return NULL;
}

static stitch_pps * find_pps(segment * seg, uint32 orig_id) {
    size_t i;
    for (i = 0; i < seg->pps_count; i++) {
        if (seg->pps[i].orig_id == orig_id) {
            return &seg->pps[i];
        }
    }
    return NULL;
}

static int id_compare_sps(const void * a, const void * b) {
    const stitch_sps * sa = (const stitch_sps *)a;
    const stitch_sps * sb = (const stitch_sps *)b;
    return (sa->orig_id < sb->orig_id) ? -1
         : (sa->orig_id > sb->orig_id) ? 1 : 0;
}

static int id_compare_pps(const void * a, const void * b) {
    const stitch_pps * pa = (const stitch_pps *)a;
    const stitch_pps * pb = (const stitch_pps *)b;
    return (pa->orig_id < pb->orig_id) ? -1
         : (pa->orig_id > pb->orig_id) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Manifest parsing                                                   */
/* ------------------------------------------------------------------ */

static int parse_manifest(const char * manifest_path, stitch_job * job) {
    FILE * f;
    char line[4096];
    size_t line_no;

    f = fopen(manifest_path, "rb");
    if (f == NULL) {
        return failf("cannot open manifest %s for reading", manifest_path);
    }

    line_no = 0;
    while (fgets(line, sizeof(line), f) != NULL) {
        char * tab;
        char * end;
        char * path;
        unsigned long duration;
        segment seg;

        line_no++;
        /* a line longer than the buffer cannot be a valid manifest entry */
        if (strchr(line, '\n') == NULL && !feof(f)) {
            fclose(f);
            return failf("manifest line %u is too long", (unsigned)line_no);
        }

        /* strip line endings */
        end = line + strlen(line);
        while (end > line && (end[-1] == '\n' || end[-1] == '\r')) {
            *--end = '\0';
        }
        if (line[0] == '\0') {
            continue;
        }

        tab = strchr(line, '\t');
        if (tab == NULL) {
            fclose(f);
            return failf("manifest line %u is missing a tab separator",
                         (unsigned)line_no);
        }
        *tab = '\0';
        path = line;
        if (path[0] == '\0') {
            fclose(f);
            return failf("manifest line %u has an empty path",
                         (unsigned)line_no);
        }
        if (strchr(tab + 1, '\t') != NULL) {
            fclose(f);
            return failf("manifest line %u has too many tab separators",
                         (unsigned)line_no);
        }

        duration = strtoul(tab + 1, &end, 10);
        if (end == tab + 1 || *end != '\0' || duration == 0
            || duration > 0xFFFFFFFFUL) {
            fclose(f);
            return failf("manifest line %u has an invalid duration",
                         (unsigned)line_no);
        }

        memset(&seg, 0, sizeof(seg));
        seg.path = strdup(path);
        if (seg.path == NULL) {
            fclose(f);
            return ERROR_MEMORY;
        }
        seg.duration_ms = (uint32)duration;
        if (append_buffer((void **)&job->segments, &job->segment_count,
                          sizeof(segment), &seg) != 0) {
            free(seg.path);
            fclose(f);
            return ERROR_MEMORY;
        }
    }

    if (job->segment_count == 0) {
        fclose(f);
        return failf("manifest %s contains no segment", manifest_path);
    }
    if (ferror(f)) {
        fclose(f);
        return failf("error while reading manifest %s", manifest_path);
    }
    fclose(f);
    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* First pass: AVCDecoderConfigurationRecord parsing                  */
/* ------------------------------------------------------------------ */

static int parse_config_record(segment * seg, stitch_job * job,
                               const byte * body, uint32 body_length) {
    uint32 pos;
    uint32 num_sps, num_pps, i;
    uint32 length_size;

    if (body_length < 7) {
        return failf("%s: truncated AVCDecoderConfigurationRecord", seg->path);
    }
    if (body[0] != 1) {
        return failf("%s: unsupported configurationVersion %u",
                     seg->path, body[0]);
    }
    if ((body[4] & 0xFC) != 0xFC) {
        return failf("%s: invalid reserved bits in lengthSizeMinusOne",
                     seg->path);
    }
    length_size = (body[4] & 0x03) + 1;
    if (length_size != 1 && length_size != 2 && length_size != 4) {
        return failf("%s: unsupported NAL length size %u",
                     seg->path, length_size);
    }
    if ((body[5] & 0xE0) != 0xE0) {
        return failf("%s: invalid reserved bits in numOfSPS", seg->path);
    }
    num_sps = body[5] & 0x1F;
    if (num_sps == 0) {
        return failf("%s: AVCDecoderConfigurationRecord has no SPS",
                     seg->path);
    }

    seg->nal_length_size = length_size;
    seg->profile = body[1];
    seg->compatibility = body[2];
    seg->level = body[3];

    pos = 6;
    for (i = 0; i < num_sps; i++) {
        uint32 nal_size;
        stitch_sps sps;
        h264_sps_info info;

        if (pos + 2 > body_length) {
            return failf("%s: truncated SPS entry", seg->path);
        }
        nal_size = ((uint32)body[pos] << 8) | body[pos + 1];
        pos += 2;
        if (nal_size == 0 || pos + nal_size > body_length) {
            return failf("%s: SPS entry overruns the configuration record",
                         seg->path);
        }
        if (h264_parse_sps(body + pos, nal_size, &info) != 0) {
            return failf("%s: malformed or unsupported SPS", seg->path);
        }
        if (find_sps(seg, info.sps_id) != NULL) {
            return failf("%s: duplicate SPS id %u", seg->path, info.sps_id);
        }

        memset(&sps, 0, sizeof(sps));
        sps.orig_id = info.sps_id;
        sps.nal_size = nal_size;
        sps.nal = (byte *)malloc(nal_size);
        if (sps.nal == NULL) {
            return ERROR_MEMORY;
        }
        memcpy(sps.nal, body + pos, nal_size);
        sps.info = info;
        if (append_buffer((void **)&seg->sps, &seg->sps_count,
                          sizeof(stitch_sps), &sps) != 0) {
            free(sps.nal);
            return ERROR_MEMORY;
        }
        pos += nal_size;
    }

    if (pos + 1 > body_length) {
        return failf("%s: missing numOfPPS", seg->path);
    }
    num_pps = body[pos++];
    if (num_pps == 0) {
        return failf("%s: AVCDecoderConfigurationRecord has no PPS",
                     seg->path);
    }
    for (i = 0; i < num_pps; i++) {
        uint32 nal_size;
        uint32 pps_id, pps_sps_id;
        stitch_pps pps;

        if (pos + 2 > body_length) {
            return failf("%s: truncated PPS entry", seg->path);
        }
        nal_size = ((uint32)body[pos] << 8) | body[pos + 1];
        pos += 2;
        if (nal_size == 0 || pos + nal_size > body_length) {
            return failf("%s: PPS entry overruns the configuration record",
                         seg->path);
        }
        if (h264_parse_pps_ids(body + pos, nal_size,
                               &pps_id, &pps_sps_id) != 0) {
            return failf("%s: malformed PPS", seg->path);
        }
        if (find_pps(seg, pps_id) != NULL) {
            return failf("%s: duplicate PPS id %u", seg->path, pps_id);
        }
        if (find_sps(seg, pps_sps_id) == NULL) {
            return failf("%s: PPS id %u references unknown SPS id %u",
                         seg->path, pps_id, pps_sps_id);
        }

        memset(&pps, 0, sizeof(pps));
        pps.orig_id = pps_id;
        pps.orig_sps_id = pps_sps_id;
        pps.nal_size = nal_size;
        pps.nal = (byte *)malloc(nal_size);
        if (pps.nal == NULL) {
            return ERROR_MEMORY;
        }
        memcpy(pps.nal, body + pos, nal_size);
        if (append_buffer((void **)&seg->pps, &seg->pps_count,
                          sizeof(stitch_pps), &pps) != 0) {
            free(pps.nal);
            return ERROR_MEMORY;
        }
        pos += nal_size;
    }

    if (pos != body_length) {
        return failf("%s: trailing bytes after the configuration record",
                     seg->path);
    }

    /*
        Assign the merged identifiers now, in ascending original id order,
        so media tag plans immediately know their final NAL lengths.
        Segments are scanned in manifest order, so cross-segment order is
        preserved. The merged avcC count fields limit a record to 31 SPS
        entries (5-bit count) and 255 PPS entries (8-bit count).
    */
    qsort(seg->sps, seg->sps_count, sizeof(stitch_sps), id_compare_sps);
    qsort(seg->pps, seg->pps_count, sizeof(stitch_pps), id_compare_pps);

    for (i = 0; i < seg->sps_count; i++) {
        stitch_sps * sps = &seg->sps[i];
        byte * rewritten;
        size_t rewritten_size;

        if (job->next_sps_id >= 31) {
            return failf("more than 31 SPS would be merged");
        }
        sps->new_id = job->next_sps_id++;
        rewritten = (byte *)malloc(sps->nal_size + 64);
        if (rewritten == NULL) {
            return ERROR_MEMORY;
        }
        if (h264_rewrite_sps_id(sps->nal, sps->nal_size, sps->new_id,
                                rewritten, sps->nal_size + 64,
                                &rewritten_size) != 0) {
            free(rewritten);
            return failf("%s: failed to rewrite SPS id", seg->path);
        }
        free(sps->nal);
        sps->nal = rewritten;
        sps->nal_size = rewritten_size;
    }

    for (i = 0; i < seg->pps_count; i++) {
        stitch_pps * pps = &seg->pps[i];
        stitch_sps * sps;
        byte * rewritten;
        size_t rewritten_size;

        sps = find_sps(seg, pps->orig_sps_id);
        if (sps == NULL) {
            return failf("%s: PPS id %u references unknown SPS id %u",
                         seg->path, pps->orig_id, pps->orig_sps_id);
        }
        pps->new_sps_id = sps->new_id;
        if (job->next_pps_id >= 255) {
            return failf("more than 255 PPS would be merged");
        }
        pps->new_id = job->next_pps_id++;
        rewritten = (byte *)malloc(pps->nal_size + 64);
        if (rewritten == NULL) {
            return ERROR_MEMORY;
        }
        if (h264_rewrite_pps_ids(pps->nal, pps->nal_size,
                                 pps->new_id, pps->new_sps_id,
                                 rewritten, pps->nal_size + 64,
                                 &rewritten_size) != 0) {
            free(rewritten);
            return failf("%s: failed to rewrite PPS ids", seg->path);
        }
        free(pps->nal);
        pps->nal = rewritten;
        pps->nal_size = rewritten_size;
    }

    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* First pass: media tag parsing                                      */
/* ------------------------------------------------------------------ */

static int parse_media_tag(segment * seg, stitch_job * job,
                           const byte * body, uint32 body_length,
                           uint32 src_dts, file_offset_t body_offset,
                           uint8 frame_type, sint32 cts,
                           int * first_tag_seen) {
    tag_plan tag;
    uint32 pos;
    uint32 relative_dts;
    int saw_vcl;

    if (seg->nal_length_size == 0) {
        return failf("%s: media tag appears before the configuration record",
                     seg->path);
    }

    memset(&tag, 0, sizeof(tag));
    tag.body_offset = body_offset;
    tag.src_body_length = body_length;
    tag.src_dts = src_dts;
    tag.cts = cts;
    tag.frame_type = frame_type;

    pos = 0;
    saw_vcl = 0;
    while (pos < body_length) {
        uint32 nal_length;
        uint32 nal_type;
        size_t nal_offset;
        nal_plan plan;

        if (pos + seg->nal_length_size > body_length) {
            free(tag.nals);
            return failf("%s: truncated NAL length field", seg->path);
        }
        if (seg->nal_length_size == 1) {
            nal_length = body[pos];
        }
        else if (seg->nal_length_size == 2) {
            nal_length = ((uint32)body[pos] << 8) | body[pos + 1];
        }
        else {
            nal_length = read_be32(body + pos);
        }
        pos += seg->nal_length_size;
        if (nal_length == 0 || pos + nal_length > body_length) {
            free(tag.nals);
            return failf("%s: NAL unit overruns the tag body", seg->path);
        }
        nal_offset = pos;
        nal_type = body[nal_offset] & 0x1F;
        if ((body[nal_offset] & 0x80) != 0) {
            free(tag.nals);
            return failf("%s: NAL unit forbidden_zero_bit is set",
                         seg->path);
        }

        memset(&plan, 0, sizeof(plan));
        plan.data_offset = nal_offset;
        plan.src_length = nal_length;
        plan.nal_type = (uint8)nal_type;

        if (nal_type == H264_NAL_CODED_SLICE
            || nal_type == H264_NAL_CODED_SLICE_IDR) {
            uint32 pps_id;
            stitch_pps * pps;
            stitch_sps * sps;
            byte * rewritten;
            size_t rewritten_size;
            size_t rewritten_cap;

            plan.is_vcl = 1;
            saw_vcl = 1;
            if (h264_parse_slice_pps_id(body + nal_offset, nal_length,
                                        &pps_id) != 0) {
                free(tag.nals);
                return failf("%s: malformed slice header", seg->path);
            }
            pps = find_pps(seg, pps_id);
            if (pps == NULL) {
                free(tag.nals);
                return failf("%s: slice references unknown PPS id %u",
                             seg->path, pps_id);
            }
            sps = find_sps(seg, pps->orig_sps_id);
            if (sps == NULL) {
                free(tag.nals);
                return failf("%s: slice references unresolved SPS id %u",
                             seg->path, pps->orig_sps_id);
            }
            plan.orig_pps_id = pps_id;

            if (nal_type == H264_NAL_CODED_SLICE_IDR) {
                int flag = h264_idr_no_output_of_prior_pics(
                    body + nal_offset, nal_length, &sps->info);
                if (flag < 0) {
                    free(tag.nals);
                    return failf("%s: malformed IDR slice header", seg->path);
                }
                if (flag == 1) {
                    free(tag.nals);
                    return failf("%s: no_output_of_prior_pics_flag=1 is not "
                                 "supported", seg->path);
                }
                tag.has_idr = 1;
            }

            /* identifiers were assigned while parsing the configuration
               record, so final rewritten sizes are known immediately */
            rewritten_cap = (size_t)nal_length + 64;
            rewritten = (byte *)malloc(rewritten_cap);
            if (rewritten == NULL) {
                free(tag.nals);
                return ERROR_MEMORY;
            }
            if (h264_rewrite_slice_pps_id(body + nal_offset, nal_length,
                                          pps->new_id, rewritten,
                                          rewritten_cap,
                                          &rewritten_size) != 0) {
                free(rewritten);
                free(tag.nals);
                return failf("%s: failed to rewrite slice PPS id", seg->path);
            }
            free(rewritten);
            plan.new_length = (uint32)rewritten_size;
        }
        else if (nal_type == H264_NAL_SPS || nal_type == H264_NAL_PPS) {
            free(tag.nals);
            return failf("%s: parameter sets are not allowed in media tags",
                         seg->path);
        }
        else if (nal_type == H264_NAL_AUD
                 || nal_type == H264_NAL_FILLER
                 || nal_type == H264_NAL_SEI) {
            if (h264_validate_non_vcl(body + nal_offset, nal_length) != 0) {
                free(tag.nals);
                return failf("%s: malformed or unsupported non-VCL NAL "
                             "unit type %u", seg->path, nal_type);
            }
            plan.new_length = nal_length;
        }
        else {
            free(tag.nals);
            return failf("%s: unsupported NAL unit type %u",
                         seg->path, nal_type);
        }

        if (append_buffer((void **)&tag.nals, &tag.nal_count,
                          sizeof(nal_plan), &plan) != 0) {
            free(tag.nals);
            return ERROR_MEMORY;
        }
        pos += nal_length;
    }

    if (pos != body_length) {
        free(tag.nals);
        return failf("%s: trailing bytes inside media tag", seg->path);
    }
    if (!saw_vcl) {
        free(tag.nals);
        return failf("%s: media tag contains no VCL NAL unit", seg->path);
    }
    if (!*first_tag_seen && !tag.has_idr) {
        free(tag.nals);
        return failf("%s: first access unit does not contain an IDR",
                     seg->path);
    }
    *first_tag_seen = 1;

    /* timing checks relative to the first media tag DTS */
    if (seg->tag_count == 0) {
        seg->first_dts = src_dts;
    }
    if (src_dts < seg->first_dts) {
        free(tag.nals);
        return failf("%s: media DTS goes backwards", seg->path);
    }
    relative_dts = src_dts - seg->first_dts;
    if (relative_dts >= seg->duration_ms) {
        free(tag.nals);
        return failf("%s: relative DTS %u ms falls outside declared duration "
                     "%u ms", seg->path, relative_dts, seg->duration_ms);
    }
    {
        int64_t pts = (int64_t)relative_dts + (int64_t)cts;
        if (pts < 0 || (uint64_t)pts >= (uint64_t)seg->duration_ms) {
            free(tag.nals);
            return failf("%s: relative PTS %lld ms falls outside declared "
                         "duration %u ms", seg->path,
                         (long long)pts, seg->duration_ms);
        }
    }
    {
        uint64_t new_dts = (uint64_t)seg->base_dts + relative_dts;
        int64_t new_pts;
        if (new_dts > 0xFFFFFFFFULL) {
            free(tag.nals);
            return failf("%s: output DTS does not fit in 32-bit FLV "
                         "timestamps", seg->path);
        }
        new_pts = (int64_t)new_dts + (int64_t)cts;
        if (new_pts < 0 || new_pts > 0xFFFFFFFFLL) {
            free(tag.nals);
            return failf("%s: output PTS does not fit in 32-bit FLV "
                         "timestamps", seg->path);
        }
        tag.new_dts = (uint32)new_dts;
    }

    {
        size_t k;
        tag.new_body_length = 5;
        for (k = 0; k < tag.nal_count; k++) {
            uint64_t size = (uint64_t)tag.new_body_length
                          + 4u + tag.nals[k].new_length;
            if (size > 0xFFFFFFFFULL) {
                free(tag.nals);
                return ERROR_MEMORY;
            }
            tag.new_body_length = (uint32)size;
        }
    }

    if (body_length > job->biggest_body) {
        job->biggest_body = body_length;
    }
    if (tag.new_body_length > job->biggest_new_body) {
        job->biggest_new_body = tag.new_body_length;
    }
    if (append_buffer((void **)&seg->tags, &seg->tag_count,
                      sizeof(tag_plan), &tag) != 0) {
        free(tag.nals);
        return ERROR_MEMORY;
    }
    job->media_tag_count++;
    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* First pass: segment file scan                                      */
/* ------------------------------------------------------------------ */

static int scan_segment(segment * seg, stitch_job * job) {
    flv_stream * in;
    flv_header header;
    flv_tag ft;
    uint32 prev_size;
    int config_seen;
    int first_tag_seen;
    int result;

    in = flv_open(seg->path);
    if (in == NULL) {
        return failf("cannot open %s for reading", seg->path);
    }

    if (flv_read_header(in, &header) != FLV_OK) {
        flv_close(in);
        return failf("%s is not a valid FLV file", seg->path);
    }
    if (header.flags != FLV_FLAG_VIDEO) {
        flv_close(in);
        return failf("%s: only video-only FLV files are supported",
                     seg->path);
    }
    if (flv_read_prev_tag_size(in, &prev_size) != FLV_OK || prev_size != 0) {
        flv_close(in);
        return failf("%s: invalid first previous tag size", seg->path);
    }

    config_seen = 0;
    first_tag_seen = 0;
    result = FLV_OK;

    while (flv_read_tag(in, &ft) == FLV_OK) {
        uint32 body_length = flv_tag_get_body_length(ft);
        uint32 timestamp = flv_tag_get_timestamp(ft);
        file_offset_t body_offset = flv_get_offset(in);
        byte * body;
        size_t read_count;

        if (ft.type != FLV_TAG_TYPE_VIDEO && ft.type != FLV_TAG_TYPE_META) {
            result = failf("%s: unsupported tag type %u",
                           seg->path, ft.type);
            break;
        }

        body = (byte *)malloc((size_t)body_length + 1);
        if (body == NULL) {
            result = ERROR_MEMORY;
            break;
        }
        read_count = flv_read_tag_body(in, body, body_length);
        if (read_count != body_length) {
            free(body);
            result = failf("%s: truncated tag body", seg->path);
            break;
        }
        if (flv_read_prev_tag_size(in, &prev_size) != FLV_OK) {
            free(body);
            result = failf("%s: missing previous tag size", seg->path);
            break;
        }
        if (prev_size != FLV_TAG_SIZE + body_length) {
            free(body);
            result = failf("%s: previous tag size does not match tag length",
                           seg->path);
            break;
        }

        if (ft.type == FLV_TAG_TYPE_META) {
            /* script tags are validated as framing only and never copied */
            free(body);
            continue;
        }

        if (body_length < 5) {
            free(body);
            result = failf("%s: truncated video tag", seg->path);
            break;
        }
        {
            uint8 frame_type = (body[0] >> 4) & 0x0F;
            uint8 codec = body[0] & 0x0F;
            uint8 packet_type = body[1];
            sint32 cts = read_signed_be24(body + 2);

            if (codec != FLV_VIDEO_TAG_CODEC_AVC) {
                free(body);
                result = failf("%s: only AVC video is supported", seg->path);
                break;
            }
            if (frame_type != FLV_VIDEO_TAG_FRAME_TYPE_KEYFRAME
                && frame_type != FLV_VIDEO_TAG_FRAME_TYPE_INTERFRAME) {
                free(body);
                result = failf("%s: unsupported video frame type %u",
                               seg->path, frame_type);
                break;
            }

            if (packet_type == FLV_AVC_PACKET_TYPE_SEQUENCE_HEADER) {
                if (config_seen || first_tag_seen) {
                    free(body);
                    result = failf("%s: each segment must contain exactly one "
                                   "configuration record before media",
                                   seg->path);
                    break;
                }
                if (cts != 0) {
                    free(body);
                    result = failf("%s: sequence header composition time must "
                                   "be zero", seg->path);
                    break;
                }
                result = parse_config_record(seg, job, body + 5,
                                             body_length - 5);
                if (result != FLV_OK) {
                    free(body);
                    break;
                }
                config_seen = 1;
            }
            else if (packet_type == FLV_AVC_PACKET_TYPE_NALU) {
                if (!config_seen) {
                    free(body);
                    result = failf("%s: media tag before configuration record",
                                   seg->path);
                    break;
                }
                result = parse_media_tag(seg, job, body + 5,
                                         body_length - 5, timestamp,
                                         body_offset + 5, frame_type, cts,
                                         &first_tag_seen);
                if (result != FLV_OK) {
                    free(body);
                    break;
                }
            }
            else if (packet_type == FLV_AVC_PACKET_TYPE_SEQUENCE_END) {
                /* end-of-sequence tags are never copied into the output */
                if (!config_seen) {
                    free(body);
                    result = failf("%s: sequence end before configuration "
                                   "record", seg->path);
                    break;
                }
            }
            else {
                free(body);
                result = failf("%s: unsupported AVC packet type %u",
                               seg->path, packet_type);
                break;
            }
        }
        free(body);
    }

    flv_close(in);
    if (result != FLV_OK) {
        return result;
    }
    if (!config_seen) {
        return failf("%s: no AVCDecoderConfigurationRecord found", seg->path);
    }
    if (seg->tag_count == 0) {
        return failf("%s: no media access unit found", seg->path);
    }
    if (!seg->tags[0].has_idr) {
        return failf("%s: first access unit does not contain an IDR",
                     seg->path);
    }
    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* Parameter set identifier assignment and cross-segment checks       */
/* ------------------------------------------------------------------ */

static int assign_identifiers_and_checks(stitch_job * job) {
    size_t i, j;
    uint32 width;
    uint32 height;
    uint8 profile;
    uint8 compatibility;
    uint8 level;

    if (job->segment_count == 0) {
        return failf("no segment to stitch");
    }

    width = job->segments[0].sps[0].info.visible_width;
    height = job->segments[0].sps[0].info.visible_height;
    profile = job->segments[0].profile;
    compatibility = job->segments[0].compatibility;
    level = job->segments[0].level;

    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];

        if (seg->profile != profile || seg->compatibility != compatibility
            || seg->level != level) {
            return failf("%s: profile/compatibility/level differs between "
                         "segments", seg->path);
        }
        for (j = 0; j < seg->sps_count; j++) {
            if (seg->sps[j].info.visible_width != width
                || seg->sps[j].info.visible_height != height) {
                return failf("%s: visible dimensions differ between segments",
                             seg->path);
            }
        }
    }

    /* new_dts was already computed from each segment's base DTS */
    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* Merged configuration record and output layout planning             */
/* ------------------------------------------------------------------ */

static byte * build_config_record(stitch_job * job, size_t * length) {
    size_t cap;
    byte * buffer;
    size_t pos;
    size_t i, j;

    /* the seven base bytes already include the single numOfSPS and numOfPPS
       count bytes; only NAL entries (2-byte length + payload) are added */
    cap = 7;
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        for (j = 0; j < seg->sps_count; j++) {
            cap += 2 + seg->sps[j].nal_size;
        }
        for (j = 0; j < seg->pps_count; j++) {
            cap += 2 + seg->pps[j].nal_size;
        }
    }

    buffer = (byte *)malloc(cap);
    if (buffer == NULL) {
        return NULL;
    }
    pos = 0;
    buffer[pos++] = 1;
    buffer[pos++] = job->segments[0].profile;
    buffer[pos++] = job->segments[0].compatibility;
    buffer[pos++] = job->segments[0].level;
    buffer[pos++] = 0xFF; /* reserved 0xFC + lengthSizeMinusOne = 3 */
    {
        size_t total_sps = 0;
        for (i = 0; i < job->segment_count; i++) {
            total_sps += job->segments[i].sps_count;
        }
        if (total_sps > 0x1F) {
            free(buffer);
            return NULL;
        }
        buffer[pos++] = (byte)(0xE0 | total_sps);
    }
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        for (j = 0; j < seg->sps_count; j++) {
            stitch_sps * sps = &seg->sps[j];
            if (sps->nal_size > 0xFFFF) {
                free(buffer);
                return NULL;
            }
            buffer[pos++] = (byte)(sps->nal_size >> 8);
            buffer[pos++] = (byte)(sps->nal_size & 0xFF);
            memcpy(buffer + pos, sps->nal, sps->nal_size);
            pos += sps->nal_size;
        }
    }
    {
        size_t total_pps = 0;
        for (i = 0; i < job->segment_count; i++) {
            total_pps += job->segments[i].pps_count;
        }
        if (total_pps > 0xFF) {
            free(buffer);
            return NULL;
        }
        buffer[pos++] = (byte)total_pps;
    }
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        for (j = 0; j < seg->pps_count; j++) {
            stitch_pps * pps = &seg->pps[j];
            if (pps->nal_size > 0xFFFF) {
                free(buffer);
                return NULL;
            }
            buffer[pos++] = (byte)(pps->nal_size >> 8);
            buffer[pos++] = (byte)(pps->nal_size & 0xFF);
            memcpy(buffer + pos, pps->nal, pps->nal_size);
            pos += pps->nal_size;
        }
    }

    if (pos != cap) {
        free(buffer);
        return NULL;
    }
    *length = pos;
    return buffer;
}

static int plan_output(stitch_job * job, size_t avcc_length,
                       size_t metadata_tag_size,
                       amf_data ** on_metadata_name,
                       amf_data ** on_metadata) {
    amf_data * meta;
    amf_data * times;
    amf_data * positions;
    amf_data * keyframes;
    file_offset_t cursor;
    file_offset_t filesize;
    size_t i, j, k;
    size_t idr_count;
    number64 duration_seconds;
    number64 video_size;
    number64 real_video_size;

    /* count IDR media tags */
    idr_count = 0;
    for (i = 0; i < job->segment_count; i++) {
        for (j = 0; j < job->segments[i].tag_count; j++) {
            if (job->segments[i].tags[j].has_idr) {
                idr_count++;
            }
        }
    }

    meta = amf_associative_array_new();
    times = amf_array_new();
    positions = amf_array_new();
    keyframes = amf_object_new();
    if (meta == NULL || times == NULL || positions == NULL
        || keyframes == NULL) {
        amf_data_free(meta);
        amf_data_free(times);
        amf_data_free(positions);
        amf_data_free(keyframes);
        return ERROR_MEMORY;
    }

    /* first pass over positions to know every tag's output offset */
    cursor = FLV_HEADER_SIZE + sizeof(uint32_be);
    cursor += metadata_tag_size;
    cursor += FLV_TAG_SIZE + 5 + (file_offset_t)avcc_length
            + sizeof(uint32_be);

    job->index_count = 0;
    free(job->index);
    job->index = NULL;
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        for (j = 0; j < seg->tag_count; j++) {
            tag_plan * tag = &seg->tags[j];
            tag->output_offset = cursor;
            if (tag->has_idr) {
                index_entry entry;
                entry.dts = tag->new_dts;
                entry.offset = cursor;
                if (append_buffer((void **)&job->index, &job->index_count,
                                  sizeof(index_entry), &entry) != 0) {
                    amf_data_free(meta);
                    amf_data_free(times);
                    amf_data_free(positions);
                    amf_data_free(keyframes);
                    return ERROR_MEMORY;
                }
            }
            cursor += FLV_TAG_SIZE + tag->new_body_length + sizeof(uint32_be);
        }
    }
    filesize = cursor;
    if (job->index_count != idr_count) {
        amf_data_free(meta);
        amf_data_free(times);
        amf_data_free(positions);
        amf_data_free(keyframes);
        return failf("internal index count mismatch");
    }

    duration_seconds = (number64)job->total_duration_ms / 1000.0;
    /*
       Match the accounting used by get_flv_info so --check accepts the
       generated metadata: every video tag (including the merged
       configuration record tag) contributes to video_data_size, and
       real_video_data_size is the sum of tag bodies minus the one-byte
       video tag header info.c subtracts per tag.
    */
    video_size = FLV_TAG_SIZE + 5 + (file_offset_t)avcc_length;
    real_video_size = 5 + avcc_length - 1;
    for (i = 0; i < job->segment_count; i++) {
        for (j = 0; j < job->segments[i].tag_count; j++) {
            tag_plan * tag = &job->segments[i].tags[j];
            video_size += FLV_TAG_SIZE + tag->new_body_length;
            real_video_size += tag->new_body_length - 1;
        }
    }

    for (k = 0; k < job->index_count; k++) {
        amf_array_push(times,
            amf_number_new((number64)job->index[k].dts / 1000.0));
        amf_array_push(positions,
            amf_number_new((number64)job->index[k].offset));
    }
    amf_object_add(keyframes, "times", times);
    amf_object_add(keyframes, "filepositions", positions);

    amf_associative_array_add(meta, "hasMetadata", amf_boolean_new(1));
    amf_associative_array_add(meta, "hasVideo", amf_boolean_new(1));
    amf_associative_array_add(meta, "hasAudio", amf_boolean_new(0));
    amf_associative_array_add(meta, "duration",
                              amf_number_new(duration_seconds));
    amf_associative_array_add(meta, "filesize",
                              amf_number_new((number64)filesize));
    amf_associative_array_add(meta, "width",
        amf_number_new(job->segments[0].sps[0].info.visible_width));
    amf_associative_array_add(meta, "height",
        amf_number_new(job->segments[0].sps[0].info.visible_height));
    amf_associative_array_add(meta, "videocodecid", amf_number_new(7));
    if (duration_seconds > 0) {
        amf_associative_array_add(meta, "framerate",
            amf_number_new((number64)job->media_tag_count
                           / duration_seconds));
        amf_associative_array_add(meta, "videodatarate",
            amf_number_new(((real_video_size / 1024.0) * 8.0)
                           / duration_seconds));
    }
    amf_associative_array_add(meta, "videosize",
                              amf_number_new(video_size));
    amf_associative_array_add(meta, "canSeekToEnd",
        amf_boolean_new(job->index_count > 0
            && job->index[job->index_count - 1].dts
               == job->segments[job->segment_count - 1]
                      .tags[job->segments[job->segment_count - 1]
                            .tag_count - 1].new_dts));
    amf_associative_array_add(meta, "hasKeyframes",
                              amf_boolean_new(job->index_count > 0));
    amf_associative_array_add(meta, "keyframes", keyframes);
    amf_associative_array_add(meta, "metadatacreator",
                              amf_str(PACKAGE_STRING));

    *on_metadata_name = amf_str("onMetaData");
    *on_metadata = meta;
    if (*on_metadata_name == NULL) {
        amf_data_free(meta);
        return ERROR_MEMORY;
    }
    return FLV_OK;
}

/* ------------------------------------------------------------------ */
/* Second pass: streaming output                                      */
/* ------------------------------------------------------------------ */

static int write_all(FILE * out, stitch_job * job,
                     const byte * config_record, size_t avcc_length,
                     amf_data * on_metadata_name, amf_data * on_metadata) {
    byte prev[4];
    byte * body_buffer;
    byte * out_buffer;
    size_t metadata_name_size;
    size_t metadata_size;
    size_t i, j;
    flv_header flvh;

    body_buffer = (byte *)malloc((size_t)job->biggest_body + 1);
    out_buffer = (byte *)malloc((size_t)job->biggest_new_body + 1);
    if (body_buffer == NULL || out_buffer == NULL) {
        free(body_buffer);
        free(out_buffer);
        return ERROR_MEMORY;
    }

    /* FLV header */
    memset(&flvh, 0, sizeof(flvh));
    memcpy(flvh.signature, FLV_SIGNATURE, 3);
    flvh.version = FLV_VERSION;
    flvh.flags = FLV_FLAG_VIDEO;
    flvh.offset = swap_uint32(FLV_HEADER_SIZE);
    if (flv_write_header(out, &flvh) != 1) {
        goto write_error;
    }
    prev[0] = prev[1] = prev[2] = prev[3] = 0;
    if (fwrite(prev, 1, 4, out) != 4) {
        goto write_error;
    }

    /* onMetaData tag */
    metadata_name_size = amf_data_size(on_metadata_name);
    metadata_size = amf_data_size(on_metadata);
    {
        flv_tag mt;
        uint32 mt_body = (uint32)(metadata_name_size + metadata_size);
        mt.type = FLV_TAG_TYPE_META;
        mt.body_length = uint32_to_uint24_be(mt_body);
        flv_tag_set_timestamp(&mt, 0);
        mt.stream_id = uint32_to_uint24_be(0);
        if (flv_write_tag(out, &mt) != 1
            || amf_data_file_write(on_metadata_name, out)
                != metadata_name_size
            || amf_data_file_write(on_metadata, out) != metadata_size) {
            goto write_error;
        }
        {
            uint32_be size = swap_uint32(FLV_TAG_SIZE + mt_body);
            if (fwrite(&size, sizeof(size), 1, out) != 1) {
                goto write_error;
            }
        }
    }

    /* merged configuration record tag */
    {
        flv_tag ct;
        uint32 body_length = 5 + (uint32)avcc_length;
        byte prefix[5];
        uint32_be size;

        ct.type = FLV_TAG_TYPE_VIDEO;
        ct.body_length = uint32_to_uint24_be(body_length);
        flv_tag_set_timestamp(&ct, 0);
        ct.stream_id = uint32_to_uint24_be(0);
        if (flv_write_tag(out, &ct) != 1) {
            goto write_error;
        }
        prefix[0] = (FLV_VIDEO_TAG_FRAME_TYPE_KEYFRAME << 4)
                  | FLV_VIDEO_TAG_CODEC_AVC;
        prefix[1] = FLV_AVC_PACKET_TYPE_SEQUENCE_HEADER;
        prefix[2] = prefix[3] = prefix[4] = 0;
        if (fwrite(prefix, 1, 5, out) != 5
            || fwrite(config_record, 1, avcc_length, out) != avcc_length) {
            goto write_error;
        }
        size = swap_uint32(FLV_TAG_SIZE + body_length);
        if (fwrite(&size, sizeof(size), 1, out) != 1) {
            goto write_error;
        }
    }

    /* media tags, one source file open at a time */
    for (i = 0; i < job->segment_count; i++) {
        segment * seg = &job->segments[i];
        FILE * src = fopen(seg->path, "rb");
        if (src == NULL) {
            free(body_buffer);
            free(out_buffer);
            return failf("cannot reopen %s for reading", seg->path);
        }

        for (j = 0; j < seg->tag_count; j++) {
            tag_plan * tag = &seg->tags[j];
            flv_tag wt;
            uint32_be size;
            uint32 out_pos;
            size_t k;

            if (lfs_fseek(src, tag->body_offset, SEEK_SET) != 0
                || fread(body_buffer, 1, tag->src_body_length, src)
                   != tag->src_body_length) {
                fclose(src);
                free(body_buffer);
                free(out_buffer);
                return failf("%s: cannot read planned media tag", seg->path);
            }

            if (lfs_ftell(out) != tag->output_offset) {
                fclose(src);
                free(body_buffer);
                free(out_buffer);
                return failf("internal error: output offset mismatch");
            }

            out_pos = 5;
            for (k = 0; k < tag->nal_count; k++) {
                nal_plan * plan = &tag->nals[k];
                const byte * nal = body_buffer + plan->data_offset;
                size_t nal_size = 0;

                if (out_pos + 4 + plan->new_length
                    > (size_t)job->biggest_new_body) {
                    fclose(src);
                    free(body_buffer);
                    free(out_buffer);
                    return ERROR_MEMORY;
                }
                if (plan->is_vcl) {
                    stitch_pps * pps = find_pps(seg, plan->orig_pps_id);
                    if (pps == NULL
                        || h264_rewrite_slice_pps_id(nal, plan->src_length,
                                                     pps->new_id,
                                                     out_buffer + out_pos + 4,
                                                     (size_t)job
                                                         ->biggest_new_body
                                                         - out_pos - 4,
                                                     &nal_size) != 0
                        || (uint32)nal_size != plan->new_length) {
                        fclose(src);
                        free(body_buffer);
                        free(out_buffer);
                        return failf("%s: slice rewrite failed", seg->path);
                    }
                }
                else {
                    memcpy(out_buffer + out_pos + 4, nal, plan->src_length);
                    nal_size = plan->src_length;
                    if ((uint32)nal_size != plan->new_length) {
                        fclose(src);
                        free(body_buffer);
                        free(out_buffer);
                        return failf("internal error: NAL length mismatch");
                    }
                }
                {
                    byte len[4];
                    len[0] = (byte)(nal_size >> 24);
                    len[1] = (byte)(nal_size >> 16);
                    len[2] = (byte)(nal_size >> 8);
                    len[3] = (byte)(nal_size & 0xFF);
                    memcpy(out_buffer + out_pos, len, 4);
                }
                out_pos += 4 + (uint32)nal_size;
            }

            if (out_pos != tag->new_body_length) {
                fclose(src);
                free(body_buffer);
                free(out_buffer);
                return failf("internal error: rewritten body length mismatch");
            }

            wt.type = FLV_TAG_TYPE_VIDEO;
            wt.body_length = uint32_to_uint24_be(tag->new_body_length);
            flv_tag_set_timestamp(&wt, tag->new_dts);
            wt.stream_id = uint32_to_uint24_be(0);
            if (flv_write_tag(out, &wt) != 1) {
                fclose(src);
                goto write_error;
            }
            {
                byte prefix[5];
                prefix[0] = (tag->frame_type << 4)
                          | FLV_VIDEO_TAG_CODEC_AVC;
                prefix[1] = FLV_AVC_PACKET_TYPE_NALU;
                write_signed_be24(prefix + 2, tag->cts);
                if (fwrite(prefix, 1, 5, out) != 5
                    || fwrite(out_buffer + 5, 1, out_pos - 5, out)
                       != out_pos - 5) {
                    fclose(src);
                    goto write_error;
                }
            }
            size = swap_uint32(FLV_TAG_SIZE + tag->new_body_length);
            if (fwrite(&size, sizeof(size), 1, out) != 1) {
                fclose(src);
                goto write_error;
            }
        }
        fclose(src);
    }

    free(body_buffer);
    free(out_buffer);
    return FLV_OK;

write_error:
    free(body_buffer);
    free(out_buffer);
    return ERROR_WRITE;
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                 */
/* ------------------------------------------------------------------ */

int stitch_flv(const char * manifest_path, const char * output_path) {
    stitch_job job;
    size_t i;
    int result;
    byte * config_record;
    size_t avcc_length;
    amf_data * on_metadata_name;
    amf_data * on_metadata;
    size_t metadata_tag_size;
    FILE * tmp;
    FILE * final_output;
    byte copy_buffer[4096];

    memset(&job, 0, sizeof(job));

    result = parse_manifest(manifest_path, &job);
    if (result != FLV_OK) {
        free_job(&job);
        return result;
    }

    /* first pass: validate and plan every segment */
    /* precompute each segment's DTS origin from declared durations so the
       single scan pass can validate and plan final timestamps directly */
    job.total_duration_ms = 0;
    for (i = 0; i < job.segment_count; i++) {
        segment * seg = &job.segments[i];
        uint64_t total;

        seg->base_dts = job.total_duration_ms;
        total = (uint64_t)job.total_duration_ms + seg->duration_ms;
        if (total > 0xFFFFFFFFULL) {
            free_job(&job);
            return failf("total duration does not fit in 32-bit FLV "
                         "timestamps");
        }
        job.total_duration_ms = (uint32)total;
    }

    for (i = 0; i < job.segment_count; i++) {
        result = scan_segment(&job.segments[i], &job);
        if (result != FLV_OK) {
            free_job(&job);
            return result;
        }
    }

    result = assign_identifiers_and_checks(&job);
    if (result != FLV_OK) {
        free_job(&job);
        return result;
    }

    config_record = build_config_record(&job, &avcc_length);
    if (config_record == NULL) {
        free_job(&job);
        return ERROR_MEMORY;
    }
    job.avcc_length = avcc_length;

    /* build metadata twice: a dry run sizes the tag before offset planning */
    on_metadata_name = NULL;
    on_metadata = NULL;
    result = plan_output(&job, avcc_length, 0,
                         &on_metadata_name, &on_metadata);
    if (result != FLV_OK) {
        free(config_record);
        free_job(&job);
        return result;
    }
    metadata_tag_size = FLV_TAG_SIZE
        + amf_data_size(on_metadata_name) + amf_data_size(on_metadata)
        + sizeof(uint32_be);
    amf_data_free(on_metadata_name);
    amf_data_free(on_metadata);

    on_metadata_name = NULL;
    on_metadata = NULL;
    result = plan_output(&job, avcc_length, metadata_tag_size,
                         &on_metadata_name, &on_metadata);
    if (result != FLV_OK) {
        free(config_record);
        free_job(&job);
        return result;
    }

    /* second pass: stream everything to a temporary file */
    tmp = flvmeta_tmpfile();
    if (tmp == NULL) {
        amf_data_free(on_metadata_name);
        amf_data_free(on_metadata);
        free(config_record);
        free_job(&job);
        return ERROR_OPEN_WRITE;
    }
    result = write_all(tmp, &job, config_record, avcc_length,
                       on_metadata_name, on_metadata);
    amf_data_free(on_metadata_name);
    amf_data_free(on_metadata);
    free(config_record);
    if (result != FLV_OK) {
        fclose(tmp);
        free_job(&job);
        return result;
    }
    if (fflush(tmp) != 0) {
        fclose(tmp);
        free_job(&job);
        return ERROR_WRITE;
    }

    /* replace the destination only after the complete output is validated */
    final_output = fopen(output_path, "wb");
    if (final_output == NULL) {
        fclose(tmp);
        free_job(&job);
        return ERROR_OPEN_WRITE;
    }
    lfs_fseek(tmp, 0, SEEK_SET);
    for (;;) {
        size_t n = fread(copy_buffer, 1, sizeof(copy_buffer), tmp);
        if (n > 0) {
            if (fwrite(copy_buffer, 1, n, final_output) != n) {
                fclose(tmp);
                fclose(final_output);
                free_job(&job);
                return ERROR_WRITE;
            }
        }
        if (n < sizeof(copy_buffer)) {
            break;
        }
    }
    if (ferror(tmp) || fclose(final_output) != 0) {
        fclose(tmp);
        free_job(&job);
        return ERROR_WRITE;
    }
    fclose(tmp);
    free_job(&job);
    return FLV_OK;
}
