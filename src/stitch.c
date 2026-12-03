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
#include "flvmeta.h"
#include "flv.h"
#include "amf.h"
#include "avc_rewrite.h"
#include "stitch.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define STITCH_MAX_SPS 31
#define STITCH_MAX_PPS 255
#define STITCH_MAX_SEGMENTS 0xFFFF

#define AVC_NAL_TYPE_SLICE     1
#define AVC_NAL_TYPE_IDR       5
#define AVC_NAL_TYPE_SEI       6
#define AVC_NAL_TYPE_SPS       7
#define AVC_NAL_TYPE_PPS       8
#define AVC_NAL_TYPE_AUD       9
#define AVC_NAL_TYPE_FILLER    12

#define SEI_PAYLOAD_USER_DATA_UNREGISTERED 5

/* structure holding a parsed SPS */
typedef struct __sps_info {
    uint32 id;
    uint8 profile;
    uint8 compatibility;
    uint8 level;
    uint32 log2_max_frame_num;
    uint32 pic_order_cnt_type;
    uint32 log2_max_pic_order_cnt_lsb;
    uint8 delta_pic_order_always_zero_flag;
    uint8 frame_mbs_only_flag;
    uint8 chroma_format_idc;
    uint8 separate_colour_plane_flag;
    uint32 width;
    uint32 height;
    uint32 coded_width;
    uint32 coded_height;
    uint32 num_ref_frames;
} sps_info;

/* structure holding a parsed PPS */
typedef struct __pps_info {
    uint32 id;
    uint32 sps_id;
    uint8 entropy_coding_mode_flag;
    uint8 bottom_field_pic_order_in_frame_present_flag;
    uint8 weighted_pred_flag;
    uint8 weighted_bipred_idc;
    uint8 redundant_pic_cnt_present_flag;
    uint32 num_ref_idx_l0_default_active_minus1;
    uint32 num_ref_idx_l1_default_active_minus1;
    uint32 num_slice_groups_minus1;
} pps_info;

typedef struct __stitch_sps {
    byte * nal;
    size_t size;
    uint32 new_id;
    sps_info info;
} stitch_sps;

typedef struct __stitch_pps {
    byte * nal;
    size_t size;
    uint32 new_id;
    pps_info info;
} stitch_pps;

typedef struct __stitch_codec {
    byte * avcc;          /* raw AVCDecoderConfigurationRecord */
    size_t avcc_size;
    uint8 profile;
    uint8 compatibility;
    uint8 level;
    uint8 length_size;
    stitch_sps * sps;
    uint32 sps_count;
    stitch_pps * pps;
    uint32 pps_count;
} stitch_codec;

typedef struct __stitch_frame {
    uint32 local_dts;
    sint32 composition_offset;
    file_offset_t body_offset;
    uint32 source_body_size;
    uint32 output_body_size;
    uint8 has_idr;
} stitch_frame;

typedef struct __stitch_segment {
    char * path;
    uint32 duration_ms;
    stitch_codec codec;
    stitch_frame * frames;
    uint32 frame_count;
    uint32 first_media_timestamp;
    uint32 frame_capacity;
} stitch_segment;

typedef struct __stitch_manifest {
    stitch_segment * segments;
    uint32 count;
    uint32 capacity;
} stitch_manifest;

/* errors inside the stitching logic that must be reported by the CLI */
#define STITCH_ERROR ERROR_STITCH

#define STITCH_FAIL(...) \
    do { \
        fprintf(stderr, "flvmeta: stitch: " __VA_ARGS__); \
        fputc('\n', stderr); \
        return STITCH_ERROR; \
    } while (0)

#define STITCH_FAIL_MSG(...) \
    do { \
        fprintf(stderr, "flvmeta: stitch: " __VA_ARGS__); \
        fputc('\n', stderr); \
    } while (0)

/*------------------------------------------------------------------------------
    small helpers
------------------------------------------------------------------------------*/

static int bit_is_set(const byte * data, size_t bit) {
    return (data[bit >> 3] & (byte)(0x80 >> (bit & 7))) != 0;
}

/* find the rbsp_stop_one_bit; all bits after it must be zero */
static int rbsp_trailing_start(const byte * rbsp, size_t size, size_t * start) {
    size_t total, i;

    if (size == 0) {
        return 0;
    }
    total = size * 8;
    for (i = total; i > 0; i--) {
        if (bit_is_set(rbsp, i - 1)) {
            size_t j;
            for (j = i; j < total; j++) {
                if (bit_is_set(rbsp, j)) {
                    return 0;
                }
            }
            *start = i - 1;
            return 1;
        }
    }
    return 0;
}

/* strict emulation prevention byte validation on the whole NAL unit */
static int validate_nal_escaping(const byte * nal, size_t size) {
    size_t i;

    if (size == 0) {
        return 0;
    }

    for (i = 1; i + 2 < size; i++) {
        if (nal[i] == 0x00 && nal[i + 1] == 0x00) {
            if (nal[i + 2] == 0x03) {
                if (i + 3 >= size || nal[i + 3] > 0x03) {
                    return 0;
                }
                i += 2;
            }
            else if (nal[i + 2] <= 0x02) {
                return 0;
            }
            else {
                i += 1;
            }
        }
    }

    if (size >= 2 && nal[size - 2] == 0x00 && nal[size - 1] == 0x00) {
        return 0;
    }
    return 1;
}

static sint32 read_composition_offset(const byte * p) {
    uint32 value;

    value = ((uint32)p[0] << 16) | ((uint32)p[1] << 8) | (uint32)p[2];
    if (value & 0x800000UL) {
        return (sint32)(value - 0x1000000UL);
    }
    return (sint32)value;
}

static int copy_bits(avc_bit_reader * r, avc_bit_writer * w, size_t from, size_t count) {
    size_t i;
    uint8 bit;

    r->bit_position = from;
    for (i = 0; i < count; i++) {
        if (!avc_bit_reader_get_bit(r, &bit)) {
            return 0;
        }
        avc_bit_writer_put_bit(w, bit);
        if (!avc_bit_writer_ok(w)) {
            return 0;
        }
    }
    return 1;
}

/*------------------------------------------------------------------------------
    SPS and PPS parsing
------------------------------------------------------------------------------*/

static int skip_hrd(avc_bit_reader * r) {
    uint32 value, i, cpb_cnt;

    if (!avc_bit_reader_get_ue(r, &cpb_cnt)) return 0;
    cpb_cnt++;
    if (cpb_cnt > 32) return 0;
    if (!avc_bit_reader_get_bits(r, 4, &value)) return 0;
    if (!avc_bit_reader_get_bits(r, 4, &value)) return 0;
    for (i = 0; i < cpb_cnt; i++) {
        uint8 bit;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    }
    if (!avc_bit_reader_get_bits(r, 5, &value)) return 0;
    if (!avc_bit_reader_get_bits(r, 5, &value)) return 0;
    if (!avc_bit_reader_get_bits(r, 5, &value)) return 0;
    if (!avc_bit_reader_get_bits(r, 5, &value)) return 0;
    return 1;
}

static int skip_vui(avc_bit_reader * r) {
    uint32 value;
    uint8 bit;

    if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_bits(r, 8, &value)) return 0;
        if (value == 255) {
            if (!avc_bit_reader_get_bits(r, 16, &value)) return 0;
            if (!avc_bit_reader_get_bits(r, 16, &value)) return 0;
        }
    }
    if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    }
    if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_bits(r, 3, &value)) return 0;
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
        if (bit) {
            if (!avc_bit_reader_get_bits(r, 8, &value)) return 0;
            if (!avc_bit_reader_get_bits(r, 8, &value)) return 0;
            if (!avc_bit_reader_get_bits(r, 8, &value)) return 0;
        }
    }
    if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
    }
    if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_bits(r, 32, &value)) return 0;
        if (!avc_bit_reader_get_bits(r, 32, &value)) return 0;
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
    }
    {
        uint8 nal_hrd, vcl_hrd;
        if (!avc_bit_reader_get_bit(r, &nal_hrd)) return 0;
        if (nal_hrd) {
            if (!skip_hrd(r)) return 0;
        }
        if (!avc_bit_reader_get_bit(r, &vcl_hrd)) return 0;
        if (vcl_hrd) {
            if (!skip_hrd(r)) return 0;
        }
        if (nal_hrd || vcl_hrd) {
            if (!avc_bit_reader_get_bit(r, &bit)) return 0; /* low_delay_hrd_flag */
        }
    }
    if (!avc_bit_reader_get_bit(r, &bit)) return 0; /* pic_struct_present_flag */
    if (!avc_bit_reader_get_bit(r, &bit)) return 0; /* bitstream_restriction_flag */
    if (bit) {
        if (!avc_bit_reader_get_bit(r, &bit)) return 0; /* motion_vectors_over_pic_boundaries_flag */
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
    }
    return 1;
}

static int parse_sps(const byte * nal, size_t nal_size, sps_info * info, byte * rbsp_buffer, size_t rbsp_capacity) {
    size_t rbsp_size, semantic_end;
    avc_bit_reader r;
    uint32 value;
    uint8 bit;
    uint8 nal_ref_idc, nal_unit_type;
    uint32 width_in_mbs, height_in_map_units;
    uint32 crop_left, crop_right, crop_top, crop_bottom;

    if (!avc_nal_header(nal, nal_size, &nal_ref_idc, &nal_unit_type) || nal_unit_type != AVC_NAL_TYPE_SPS) {
        return 0;
    }
    if (!validate_nal_escaping(nal, nal_size)) {
        return 0;
    }
    if (!avc_rbsp_from_nal(nal, nal_size, rbsp_buffer, rbsp_capacity, &rbsp_size)) {
        return 0;
    }
    if (rbsp_size < 4) {
        return 0;
    }
    if (!rbsp_trailing_start(rbsp_buffer, rbsp_size, &semantic_end)) {
        return 0;
    }

    avc_bit_reader_init(&r, rbsp_buffer, rbsp_size);
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;

    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;
    info->profile = (uint8)value;
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;
    info->compatibility = (uint8)value;
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;
    info->level = (uint8)value;

    /* Baseline profile, no chroma format extension */
    if (info->profile != 66) {
        return 0;
    }
    info->chroma_format_idc = 1;
    info->separate_colour_plane_flag = 0;

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->id = value;

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->log2_max_frame_num = value;

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->pic_order_cnt_type = value;
    info->log2_max_pic_order_cnt_lsb = 0;
    info->delta_pic_order_always_zero_flag = 0;
    if (info->pic_order_cnt_type == 0) {
        if (!avc_bit_reader_get_ue(&r, &value)) return 0;
        info->log2_max_pic_order_cnt_lsb = value;
    }
    else if (info->pic_order_cnt_type == 1) {
        sint32 svalue;
        uint32 i, count;
        if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
        info->delta_pic_order_always_zero_flag = bit;
        if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        if (!avc_bit_reader_get_ue(&r, &count)) return 0;
        if (count > 256) return 0;
        for (i = 0; i < count; i++) {
            if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        }
    }
    else if (info->pic_order_cnt_type != 2) {
        return 0;
    }

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->num_ref_frames = value;

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0; /* gaps_in_frame_num_value_allowed_flag */

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    width_in_mbs = value + 1;
    if (width_in_mbs > 512) return 0;
    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    height_in_map_units = value + 1;
    if (height_in_map_units > 512) return 0;

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    info->frame_mbs_only_flag = bit;
    if (!info->frame_mbs_only_flag) {
        return 0; /* single progressive layer only */
    }

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0; /* direct_8x8_inference_flag */

    crop_left = crop_right = crop_top = crop_bottom = 0;
    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    if (bit) {
        if (!avc_bit_reader_get_ue(&r, &crop_left)) return 0;
        if (!avc_bit_reader_get_ue(&r, &crop_right)) return 0;
        if (!avc_bit_reader_get_ue(&r, &crop_top)) return 0;
        if (!avc_bit_reader_get_ue(&r, &crop_bottom)) return 0;
        if (crop_left > 1024 || crop_right > 1024 || crop_top > 1024 || crop_bottom > 1024) {
            return 0;
        }
    }

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    if (bit) {
        if (!skip_vui(&r)) return 0;
    }

    if (r.bit_position != semantic_end) {
        return 0;
    }

    info->coded_width = width_in_mbs * 16;
    info->coded_height = height_in_map_units * 16;
    info->width = width_in_mbs * 16 - (crop_left + crop_right) * 2;
    info->height = height_in_map_units * 16 - (crop_top + crop_bottom) * 2;

    if (info->width == 0 || info->height == 0) {
        return 0;
    }
    return 1;
}

static int parse_pps(const byte * nal, size_t nal_size, pps_info * info, byte * rbsp_buffer, size_t rbsp_capacity) {
    size_t rbsp_size, semantic_end;
    avc_bit_reader r;
    uint32 value;
    uint8 bit;
    uint8 nal_ref_idc, nal_unit_type;
    sint32 svalue;

    if (!avc_nal_header(nal, nal_size, &nal_ref_idc, &nal_unit_type) || nal_unit_type != AVC_NAL_TYPE_PPS) {
        return 0;
    }
    if (!validate_nal_escaping(nal, nal_size)) {
        return 0;
    }
    if (!avc_rbsp_from_nal(nal, nal_size, rbsp_buffer, rbsp_capacity, &rbsp_size)) {
        return 0;
    }
    if (!rbsp_trailing_start(rbsp_buffer, rbsp_size, &semantic_end)) {
        return 0;
    }

    avc_bit_reader_init(&r, rbsp_buffer, rbsp_size);
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->id = value;
    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->sps_id = value;

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    info->entropy_coding_mode_flag = bit;
    if (info->entropy_coding_mode_flag != 0) {
        return 0; /* CAVLC only */
    }
    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    info->bottom_field_pic_order_in_frame_present_flag = bit;

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->num_slice_groups_minus1 = value;
    if (info->num_slice_groups_minus1 != 0) {
        return 0; /* FMO is not supported */
    }

    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->num_ref_idx_l0_default_active_minus1 = value;
    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    info->num_ref_idx_l1_default_active_minus1 = value;

    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    info->weighted_pred_flag = bit;
    if (!avc_bit_reader_get_bits(&r, 2, &value)) return 0;
    info->weighted_bipred_idc = (uint8)value;

    if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
    if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
    if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
    if (!avc_bit_reader_get_bit(&r, &bit)) return 0; /* deblocking_filter_control_present_flag */
    if (!avc_bit_reader_get_bit(&r, &bit)) return 0; /* constrained_intra_pred_flag */
    if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    info->redundant_pic_cnt_present_flag = bit;

    if (r.bit_position != semantic_end) {
        return 0;
    }
    return 1;
}

/*------------------------------------------------------------------------------
    parameter set rewriting
------------------------------------------------------------------------------*/

static int rewrite_param_set(const byte * nal, size_t nal_size, int is_sps, uint32 new_id, uint32 new_sps_id, byte * out, size_t out_capacity, size_t * out_size) {
    byte * rbsp_in;
    byte * rbsp_out;
    size_t rbsp_size, semantic_end, id_start, id_end, sps_end;
    avc_bit_reader r;
    avc_bit_writer w;
    uint32 value;
    int result;

    result = 0;
    rbsp_in = (byte *)malloc(nal_size + 8);
    rbsp_out = (byte *)malloc(nal_size * 2 + 64);
    if (rbsp_in == NULL || rbsp_out == NULL) {
        free(rbsp_in);
        free(rbsp_out);
        return 0;
    }
    if (!validate_nal_escaping(nal, nal_size)) goto done;
    if (!avc_rbsp_from_nal(nal, nal_size, rbsp_in, nal_size + 8, &rbsp_size)) goto done;
    if (!rbsp_trailing_start(rbsp_in, rbsp_size, &semantic_end)) goto done;

    avc_bit_reader_init(&r, rbsp_in, rbsp_size);
    if (!avc_bit_reader_get_bits(&r, 8, &value)) goto done;

    if (is_sps) {
        if (!avc_bit_reader_get_bits(&r, 8, &value)) goto done;
        if (!avc_bit_reader_get_bits(&r, 8, &value)) goto done;
        if (!avc_bit_reader_get_bits(&r, 8, &value)) goto done;
        id_start = r.bit_position;
        if (!avc_bit_reader_get_ue(&r, &value)) goto done;
        id_end = r.bit_position;
    }
    else {
        id_start = r.bit_position;
        if (!avc_bit_reader_get_ue(&r, &value)) goto done;
        id_end = r.bit_position;
    }

    avc_bit_writer_init(&w, rbsp_out, nal_size * 2 + 64);
    if (!copy_bits(&r, &w, 0, id_start)) goto done;
    avc_bit_writer_put_ue(&w, new_id);
    if (!avc_bit_writer_ok(&w)) goto done;

    if (is_sps) {
        if (!copy_bits(&r, &w, id_end, semantic_end - id_end)) goto done;
    }
    else {
        /* rewrite the sequence parameter set reference */
        r.bit_position = id_end;
        if (!avc_bit_reader_get_ue(&r, &value)) goto done;
        sps_end = r.bit_position;
        avc_bit_writer_put_ue(&w, new_sps_id);
        if (!avc_bit_writer_ok(&w)) goto done;
        if (!copy_bits(&r, &w, sps_end, semantic_end - sps_end)) goto done;
    }

    avc_bit_writer_put_bit(&w, 1);
    if (!avc_bit_writer_ok(&w)) goto done;
    if (!avc_nal_from_rbsp(rbsp_out, avc_bit_writer_bytes(&w), out, out_capacity, out_size)) goto done;
    result = 1;

done:
    free(rbsp_in);
    free(rbsp_out);
    return result;
}

/*------------------------------------------------------------------------------
    slice header parsing and rewriting
------------------------------------------------------------------------------*/

static int slice_basic(const byte * rbsp, size_t rbsp_size, uint32 * first_mb, uint32 * slice_type, uint32 * pps_id, size_t * pps_start, size_t * pps_end) {
    avc_bit_reader r;
    uint32 value;

    avc_bit_reader_init(&r, rbsp, rbsp_size);
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;
    if (!avc_bit_reader_get_ue(&r, first_mb)) return 0;
    if (!avc_bit_reader_get_ue(&r, slice_type)) return 0;
    *pps_start = r.bit_position;
    if (!avc_bit_reader_get_ue(&r, pps_id)) return 0;
    *pps_end = r.bit_position;
    return 1;
}

static int skip_pred_weight_table(avc_bit_reader * r, uint32 num_ref_idx, uint8 chroma_format_idc) {
    uint32 value, i, j;
    uint8 bit;
    sint32 svalue;

    if (!avc_bit_reader_get_ue(r, &value)) return 0;
    if (chroma_format_idc != 0) {
        if (!avc_bit_reader_get_ue(r, &value)) return 0;
    }
    for (i = 0; i < num_ref_idx; i++) {
        if (!avc_bit_reader_get_bit(r, &bit)) return 0;
        if (bit) {
            if (!avc_bit_reader_get_se(r, &svalue)) return 0;
            if (!avc_bit_reader_get_se(r, &svalue)) return 0;
        }
        if (chroma_format_idc != 0) {
            if (!avc_bit_reader_get_bit(r, &bit)) return 0;
            if (bit) {
                for (j = 0; j < 2; j++) {
                    if (!avc_bit_reader_get_se(r, &svalue)) return 0;
                    if (!avc_bit_reader_get_se(r, &svalue)) return 0;
                }
            }
        }
    }
    return 1;
}

/* parse an IDR slice header up to no_output_of_prior_pics_flag */
static int parse_idr_prior_flag(const byte * rbsp, size_t rbsp_size, const sps_info * sps, const pps_info * pps, uint32 nal_ref_idc, uint8 * no_output_flag) {
    avc_bit_reader r;
    uint32 value, slice_type, pps_id, num_ref_idx_l0, num_ref_idx_l1;
    uint8 bit, field_pic;
    sint32 svalue;

    avc_bit_reader_init(&r, rbsp, rbsp_size);
    if (!avc_bit_reader_get_bits(&r, 8, &value)) return 0;
    if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    if (!avc_bit_reader_get_ue(&r, &slice_type)) return 0;
    if (!avc_bit_reader_get_ue(&r, &pps_id)) return 0;
    if (pps_id != pps->id) return 0;

    if (!avc_bit_reader_get_bits(&r, sps->log2_max_frame_num + 4, &value)) return 0;

    field_pic = 0;
    if (!sps->frame_mbs_only_flag) {
        if (!avc_bit_reader_get_bit(&r, &field_pic)) return 0;
        if (field_pic) {
            if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
        }
    }

    if (!avc_bit_reader_get_ue(&r, &value)) return 0; /* idr_pic_id */

    if (sps->pic_order_cnt_type == 0) {
        if (!avc_bit_reader_get_bits(&r, sps->log2_max_pic_order_cnt_lsb + 4, &value)) return 0;
        if (pps->bottom_field_pic_order_in_frame_present_flag && !field_pic) {
            if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        }
    }
    else if (sps->pic_order_cnt_type == 1 && !sps->delta_pic_order_always_zero_flag) {
        if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        if (pps->bottom_field_pic_order_in_frame_present_flag && !field_pic) {
            if (!avc_bit_reader_get_se(&r, &svalue)) return 0;
        }
    }

    if (pps->redundant_pic_cnt_present_flag) {
        if (!avc_bit_reader_get_ue(&r, &value)) return 0;
    }

    if ((slice_type % 5) == 1) {
        if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
    }

    num_ref_idx_l0 = pps->num_ref_idx_l0_default_active_minus1 + 1;
    num_ref_idx_l1 = pps->num_ref_idx_l1_default_active_minus1 + 1;

    if ((slice_type % 5) == 0 || (slice_type % 5) == 3 || (slice_type % 5) == 1) {
        if (!avc_bit_reader_get_bit(&r, &bit)) return 0;
        if (bit) {
            if (!avc_bit_reader_get_ue(&r, &value)) return 0;
            num_ref_idx_l0 = value + 1;
            if ((slice_type % 5) == 1) {
                if (!avc_bit_reader_get_ue(&r, &value)) return 0;
                num_ref_idx_l1 = value + 1;
            }
        }
    }

    if ((slice_type % 5) != 2 && (slice_type % 5) != 4) {
        uint32 modification;
        for (;;) {
            if (!avc_bit_reader_get_ue(&r, &modification)) return 0;
            if (modification == 3) break;
            if (modification > 2) return 0;
            if (!avc_bit_reader_get_ue(&r, &value)) return 0;
        }
    }

    if (pps->weighted_pred_flag && ((slice_type % 5) == 0 || (slice_type % 5) == 3)) {
        if (!skip_pred_weight_table(&r, num_ref_idx_l0, sps->chroma_format_idc)) return 0;
    }
    else if (pps->weighted_bipred_idc == 1 && (slice_type % 5) == 1) {
        if (!skip_pred_weight_table(&r, num_ref_idx_l0, sps->chroma_format_idc)) return 0;
        if (!skip_pred_weight_table(&r, num_ref_idx_l1, sps->chroma_format_idc)) return 0;
    }

    if (nal_ref_idc != 0) {
        if (!avc_bit_reader_get_bit(&r, no_output_flag)) return 0;
    }
    else {
        *no_output_flag = 0;
    }
    return 1;
}

static int rewrite_slice(const byte * nal, size_t nal_size, uint32 new_pps_id, byte * out, size_t out_capacity, size_t * out_size) {
    byte * rbsp_in;
    byte * rbsp_out;
    size_t rbsp_size, semantic_end, pps_start, pps_end;
    uint32 first_mb, slice_type, pps_id;
    avc_bit_reader r;
    avc_bit_writer w;
    int result;

    result = 0;
    rbsp_in = (byte *)malloc(nal_size + 8);
    rbsp_out = (byte *)malloc(nal_size * 2 + 64);
    if (rbsp_in == NULL || rbsp_out == NULL) {
        free(rbsp_in);
        free(rbsp_out);
        return 0;
    }
    if (!validate_nal_escaping(nal, nal_size)) goto done;
    if (!avc_rbsp_from_nal(nal, nal_size, rbsp_in, nal_size + 8, &rbsp_size)) goto done;
    if (!rbsp_trailing_start(rbsp_in, rbsp_size, &semantic_end)) goto done;
    if (!slice_basic(rbsp_in, rbsp_size, &first_mb, &slice_type, &pps_id, &pps_start, &pps_end)) goto done;
    if (semantic_end < pps_end) goto done;

    avc_bit_writer_init(&w, rbsp_out, nal_size * 2 + 64);
    avc_bit_reader_init(&r, rbsp_in, rbsp_size);
    if (!copy_bits(&r, &w, 0, pps_start)) goto done;
    avc_bit_writer_put_ue(&w, new_pps_id);
    if (!avc_bit_writer_ok(&w)) goto done;
    if (!copy_bits(&r, &w, pps_end, semantic_end - pps_end)) goto done;
    avc_bit_writer_put_bit(&w, 1);
    if (!avc_bit_writer_ok(&w)) goto done;
    if (!avc_nal_from_rbsp(rbsp_out, avc_bit_writer_bytes(&w), out, out_capacity, out_size)) goto done;
    result = 1;

done:
    free(rbsp_in);
    free(rbsp_out);
    return result;
}

/*------------------------------------------------------------------------------
    parameter set lookup and SEI validation
------------------------------------------------------------------------------*/

static stitch_sps * find_sps(stitch_codec * codec, uint32 id) {
    uint32 i;
    for (i = 0; i < codec->sps_count; i++) {
        if (codec->sps[i].info.id == id) {
            return &codec->sps[i];
        }
    }
    return NULL;
}

static stitch_pps * find_pps(stitch_codec * codec, uint32 id) {
    uint32 i;
    for (i = 0; i < codec->pps_count; i++) {
        if (codec->pps[i].info.id == id) {
            return &codec->pps[i];
        }
    }
    return NULL;
}

static int sei_is_user_data(const byte * nal, size_t nal_size) {
    byte * rbsp;
    size_t rbsp_size, p;
    uint32 messages;
    int result;

    if (nal_size < 2) {
        return 0;
    }
    rbsp = (byte *)malloc(nal_size + 8);
    if (rbsp == NULL) {
        return 0;
    }
    result = 0;
    if (!avc_rbsp_from_nal(nal, nal_size, rbsp, nal_size + 8, &rbsp_size)) {
        free(rbsp);
        return 0;
    }

    p = 1;
    messages = 0;
    while (p < rbsp_size) {
        uint32 payload_type, payload_size;
        if (rbsp_size - p == 1 && rbsp[p] == 0x80) {
            break;
        }
        payload_type = 0;
        while (p < rbsp_size && rbsp[p] == 0xFF) {
            payload_type += 255;
            p++;
        }
        if (p >= rbsp_size) break;
        payload_type += rbsp[p++];

        payload_size = 0;
        while (p < rbsp_size && rbsp[p] == 0xFF) {
            payload_size += 255;
            p++;
        }
        if (p >= rbsp_size) break;
        payload_size += rbsp[p++];

        if (payload_size > rbsp_size - p) {
            free(rbsp);
            return 0;
        }
        if (payload_type != SEI_PAYLOAD_USER_DATA_UNREGISTERED) {
            free(rbsp);
            return 0;
        }
        p += payload_size;
        messages++;
    }
    if (messages > 0 && (p == rbsp_size || (rbsp_size - p == 1 && rbsp[p] == 0x80))) {
        result = 1;
    }
    free(rbsp);
    return result;
}

/*------------------------------------------------------------------------------
    media body parsing and rewriting
------------------------------------------------------------------------------*/

/*
    Parse and rewrite a FLV AVC media tag body. The output contains the FLV
    video header (5 bytes, verbatim) and the NAL units with four byte lengths.
    On an IDR with no_output_of_prior_pics_flag set to 1 the function returns
    STITCH_ERROR after printing a diagnostic.
*/
static int rewrite_media_body(stitch_codec * codec, const byte * body, uint32 body_size, byte * out, size_t out_capacity, uint32 * out_size, uint8 * has_idr, uint32 tag_offset) {
    uint32 position;
    size_t out_position;
    byte * rbsp;

    *has_idr = 0;
    if (body_size < 5 || codec->length_size == 0) {
        return 0;
    }
    out[0] = body[0];
    out[1] = body[1];
    out[2] = body[2];
    out[3] = body[3];
    out[4] = body[4];
    out_position = 5;
    position = 5;

    rbsp = (byte *)malloc(1 << 20);
    if (rbsp == NULL) {
        return 0;
    }

    while (position < body_size) {
        uint32 length, offset, nal_offset;
        byte * rewritten;
        size_t rewritten_size, cap, rbsp_size;
        uint8 nal_ref_idc, nal_unit_type;

        offset = position;
        if (codec->length_size == 4) {
            length = (uint32)body[position] << 24;
            length |= (uint32)body[position + 1] << 16;
            length |= (uint32)body[position + 2] << 8;
            length |= (uint32)body[position + 3];
            position += 4;
        }
        else if (codec->length_size == 2) {
            length = ((uint32)body[position] << 8) | (uint32)body[position + 1];
            position += 2;
        }
        else {
            length = body[position];
            position += 1;
        }
        if (position > body_size || length == 0 || length > body_size - position) {
            free(rbsp);
            return 0;
        }
        nal_offset = position;
        if (!avc_nal_header(body + nal_offset, length, &nal_ref_idc, &nal_unit_type)) {
            free(rbsp);
            return 0;
        }

        rewritten = NULL;
        rewritten_size = 0;
        cap = (size_t)length * 2 + 64;

        if (nal_unit_type == AVC_NAL_TYPE_SLICE || nal_unit_type == AVC_NAL_TYPE_IDR) {
            stitch_pps * pps;
            uint32 first_mb, slice_type, pps_id;
            size_t pps_start, pps_end;

            if (!validate_nal_escaping(body + nal_offset, length)) {
                free(rbsp);
                return 0;
            }
            if (!avc_rbsp_from_nal(body + nal_offset, length, rbsp, 1 << 20, &rbsp_size)) {
                free(rbsp);
                return 0;
            }
            if (!slice_basic(rbsp, rbsp_size, &first_mb, &slice_type, &pps_id, &pps_start, &pps_end)) {
                free(rbsp);
                return 0;
            }
            pps = find_pps(codec, pps_id);
            if (pps == NULL) {
                free(rbsp);
                STITCH_FAIL_MSG("slice at %u references an unknown PPS id %u", (unsigned)(tag_offset + 11 + offset), (unsigned)pps_id);
                return STITCH_ERROR;
            }
            if (nal_unit_type == AVC_NAL_TYPE_IDR) {
                stitch_sps * sps = find_sps(codec, pps->info.sps_id);
                uint8 no_output_flag;
                if (sps == NULL) {
                    free(rbsp);
                    return 0;
                }
                if (!parse_idr_prior_flag(rbsp, rbsp_size, &sps->info, &pps->info, nal_ref_idc, &no_output_flag)) {
                    free(rbsp);
                    return 0;
                }
                if (no_output_flag != 0) {
                    free(rbsp);
                    STITCH_FAIL_MSG("IDR no_output_of_prior_pics_flag is 1 at %u, unsupported", (unsigned)(tag_offset + 11 + offset));
                    return STITCH_ERROR;
                }
                *has_idr = 1;
            }

            rewritten = (byte *)malloc(cap);
            if (rewritten == NULL) {
                free(rbsp);
                return 0;
            }
            if (!rewrite_slice(body + nal_offset, length, pps->new_id, rewritten, cap, &rewritten_size)) {
                free(rewritten);
                free(rbsp);
                return 0;
            }
        }
        else if (nal_unit_type == AVC_NAL_TYPE_SEI) {
            if (!sei_is_user_data(body + nal_offset, length)) {
                free(rbsp);
                STITCH_FAIL_MSG("unsupported SEI message at %u", (unsigned)(tag_offset + 11 + offset));
                return STITCH_ERROR;
            }
        }
        else if (nal_unit_type == AVC_NAL_TYPE_SPS || nal_unit_type == AVC_NAL_TYPE_PPS) {
            free(rbsp);
            STITCH_FAIL_MSG("parameter set inside media data at %u", (unsigned)(tag_offset + 11 + offset));
            return STITCH_ERROR;
        }
        else if (nal_unit_type != AVC_NAL_TYPE_AUD && nal_unit_type != AVC_NAL_TYPE_FILLER) {
            free(rbsp);
            STITCH_FAIL_MSG("unsupported NAL unit type %u at %u", (unsigned)nal_unit_type, (unsigned)(tag_offset + 11 + offset));
            return STITCH_ERROR;
        }

        if (rewritten == NULL) {
            rewritten = (byte *)malloc(length);
            if (rewritten == NULL) {
                free(rbsp);
                return 0;
            }
            memcpy(rewritten, body + nal_offset, length);
            rewritten_size = length;
        }

        if (out_position + 4 + rewritten_size > out_capacity) {
            free(rewritten);
            free(rbsp);
            return 0;
        }
        out[out_position++] = (byte)(rewritten_size >> 24);
        out[out_position++] = (byte)(rewritten_size >> 16);
        out[out_position++] = (byte)(rewritten_size >> 8);
        out[out_position++] = (byte)rewritten_size;
        memcpy(out + out_position, rewritten, rewritten_size);
        out_position += rewritten_size;

        free(rewritten);
        position = nal_offset + length;
    }

    free(rbsp);
    *out_size = (uint32)out_position;
    return 1;
}

/*------------------------------------------------------------------------------
    avcC parsing
------------------------------------------------------------------------------*/

static int parse_avcc(stitch_codec * codec, const byte * record, size_t record_size, uint32 tag_offset) {
    size_t position;
    uint32 count, i;
    uint8 value;

    if (record_size < 7) {
        STITCH_FAIL("truncated AVC decoder configuration record at %u", (unsigned)tag_offset);
    }
    if (record[0] != 1) {
        STITCH_FAIL("invalid AVC decoder configuration version %u at %u", (unsigned)record[0], (unsigned)tag_offset);
    }
    codec->profile = record[1];
    codec->compatibility = record[2];
    codec->level = record[3];
    value = record[4];
    if ((value & 0xFC) != 0xFC) {
        STITCH_FAIL("invalid AVC decoder configuration reserved bits at %u", (unsigned)tag_offset);
    }
    value = (uint8)((value & 0x03) + 1);
    if (value != 1 && value != 2 && value != 4) {
        STITCH_FAIL("unsupported AVC NAL length field size %u at %u", (unsigned)value, (unsigned)tag_offset);
    }
    codec->length_size = value;

    value = record[5];
    if ((value & 0xE0) != 0xE0) {
        STITCH_FAIL("invalid AVC decoder configuration reserved bits at %u", (unsigned)tag_offset);
    }
    count = value & 0x1F;
    if (count == 0 || count > STITCH_MAX_SPS) {
        STITCH_FAIL("invalid number of SPS in AVC decoder configuration at %u", (unsigned)tag_offset);
    }
    position = 6;
    codec->sps = (stitch_sps *)calloc(count, sizeof(stitch_sps));
    if (codec->sps == NULL) {
        return ERROR_MEMORY;
    }
    codec->sps_count = count;

    for (i = 0; i < count; i++) {
        uint32 length;
        byte * rbsp;
        if (position + 2 > record_size) {
            STITCH_FAIL("truncated SPS length in AVC decoder configuration at %u", (unsigned)tag_offset);
        }
        length = ((uint32)record[position] << 8) | record[position + 1];
        position += 2;
        if (length == 0 || length > record_size - position) {
            STITCH_FAIL("invalid SPS length in AVC decoder configuration at %u", (unsigned)tag_offset);
        }
        codec->sps[i].nal = (byte *)malloc(length);
        rbsp = (byte *)malloc((size_t)length * 2 + 64);
        if (codec->sps[i].nal == NULL || rbsp == NULL) {
            free(rbsp);
            return ERROR_MEMORY;
        }
        memcpy(codec->sps[i].nal, record + position, length);
        codec->sps[i].size = length;
        if (!parse_sps(codec->sps[i].nal, length, &codec->sps[i].info, rbsp, (size_t)length * 2 + 64)) {
            free(rbsp);
            STITCH_FAIL("unsupported or invalid SPS at %u", (unsigned)tag_offset);
        }
        if (codec->sps[i].info.profile != codec->profile
        || codec->sps[i].info.compatibility != codec->compatibility
        || codec->sps[i].info.level != codec->level) {
            free(rbsp);
            STITCH_FAIL("SPS profile/compatibility/level mismatch at %u", (unsigned)tag_offset);
        }
        if (find_sps(codec, codec->sps[i].info.id) != &codec->sps[i]) {
            free(rbsp);
            STITCH_FAIL("duplicate SPS id %u at %u", (unsigned)codec->sps[i].info.id, (unsigned)tag_offset);
        }
        free(rbsp);
        position += length;
    }

    if (position >= record_size) {
        STITCH_FAIL("truncated PPS count in AVC decoder configuration at %u", (unsigned)tag_offset);
    }
    count = record[position++];
    if (count > STITCH_MAX_PPS) {
        STITCH_FAIL("invalid number of PPS in AVC decoder configuration at %u", (unsigned)tag_offset);
    }
    if (count > 0) {
        codec->pps = (stitch_pps *)calloc(count, sizeof(stitch_pps));
        if (codec->pps == NULL) {
            return ERROR_MEMORY;
        }
        codec->pps_count = count;
    }

    for (i = 0; i < count; i++) {
        uint32 length;
        byte * rbsp;
        stitch_sps * sps;
        if (position + 2 > record_size) {
            STITCH_FAIL("truncated PPS length in AVC decoder configuration at %u", (unsigned)tag_offset);
        }
        length = ((uint32)record[position] << 8) | record[position + 1];
        position += 2;
        if (length == 0 || length > record_size - position) {
            STITCH_FAIL("invalid PPS length in AVC decoder configuration at %u", (unsigned)tag_offset);
        }
        codec->pps[i].nal = (byte *)malloc(length);
        rbsp = (byte *)malloc((size_t)length * 2 + 64);
        if (codec->pps[i].nal == NULL || rbsp == NULL) {
            free(rbsp);
            return ERROR_MEMORY;
        }
        memcpy(codec->pps[i].nal, record + position, length);
        codec->pps[i].size = length;
        if (!parse_pps(codec->pps[i].nal, length, &codec->pps[i].info, rbsp, (size_t)length * 2 + 64)) {
            free(rbsp);
            STITCH_FAIL("unsupported or invalid PPS at %u", (unsigned)tag_offset);
        }
        sps = find_sps(codec, codec->pps[i].info.sps_id);
        if (sps == NULL) {
            free(rbsp);
            STITCH_FAIL("PPS references an unknown SPS at %u", (unsigned)tag_offset);
        }
        if (find_pps(codec, codec->pps[i].info.id) != &codec->pps[i]) {
            free(rbsp);
            STITCH_FAIL("duplicate PPS id %u at %u", (unsigned)codec->pps[i].info.id, (unsigned)tag_offset);
        }
        free(rbsp);
        position += length;
    }

    if (position != record_size) {
        STITCH_FAIL("trailing data in AVC decoder configuration at %u", (unsigned)tag_offset);
    }

    codec->avcc = (byte *)malloc(record_size);
    if (codec->avcc == NULL) {
        return ERROR_MEMORY;
    }
    memcpy(codec->avcc, record, record_size);
    codec->avcc_size = record_size;
    return OK;
}

/*------------------------------------------------------------------------------
    first pass: parse one segment
------------------------------------------------------------------------------*/

static int segment_add_frame(stitch_segment * segment, stitch_frame * frame) {
    if (segment->frame_count == segment->frame_capacity) {
        uint32 capacity;
        stitch_frame * frames;
        capacity = segment->frame_capacity == 0 ? 64 : segment->frame_capacity * 2;
        frames = (stitch_frame *)realloc(segment->frames, capacity * sizeof(stitch_frame));
        if (frames == NULL) {
            return 0;
        }
        segment->frames = frames;
        segment->frame_capacity = capacity;
    }
    segment->frames[segment->frame_count++] = *frame;
    return 1;
}

static int validate_segment_times(stitch_segment * segment);

/*
    Inspect one segment.

    When `probe` is nonzero only the AVC sequence header is parsed and the
    media tags are validated, without recording frames. When `probe` is zero
    the frames are recorded and sized, which requires the new parameter set
    identifiers to be assigned already.
*/
static int scan_segment(stitch_segment * segment, int probe) {
    flv_stream * stream;
    flv_tag tag;
    flv_header header;
    byte * body;
    uint32 body_size;
    uint32 prev_tag_size;
    int result, status;
    uint32 have_avcc, have_media;

    stream = flv_open(segment->path);
    if (stream == NULL) {
        STITCH_FAIL("cannot open %s for reading", segment->path);
    }
    if (flv_read_header(stream, &header) != FLV_OK) {
        flv_close(stream);
        STITCH_FAIL("%s is not a valid FLV file", segment->path);
    }

    have_avcc = 0;
    have_media = 0;
    body = NULL;
    body_size = 0;
    segment->first_media_timestamp = 0;
    if (!probe) {
        segment->frame_count = 0;
    }

    while (flv_read_tag(stream, &tag) == FLV_OK) {
        file_offset_t tag_offset;
        uint32 timestamp;

        tag_offset = flv_get_current_tag_offset(stream);
        timestamp = flv_tag_get_timestamp(tag);
        body_size = flv_tag_get_body_length(tag);
        if (body_size > 0) {
            byte * new_body = (byte *)realloc(body, body_size);
            if (new_body == NULL) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("memory allocation error");
            }
            body = new_body;
            if (flv_read_tag_body(stream, body, body_size) < body_size) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("truncated tag body at %u in %s", (unsigned)tag_offset, segment->path);
            }
        }

        if (flv_read_prev_tag_size(stream, &prev_tag_size) != FLV_OK) {
            free(body);
            flv_close(stream);
            STITCH_FAIL("truncated previous tag size in %s", segment->path);
        }
        if (prev_tag_size != body_size + FLV_TAG_SIZE) {
            free(body);
            flv_close(stream);
            STITCH_FAIL("invalid previous tag size at %u in %s", (unsigned)tag_offset, segment->path);
        }

        if (tag.type == FLV_TAG_TYPE_AUDIO) {
            free(body);
            flv_close(stream);
            STITCH_FAIL("%s contains audio data, only AVC video is supported", segment->path);
        }
        else if (tag.type == FLV_TAG_TYPE_META) {
            continue;
        }
        else if (tag.type != FLV_TAG_TYPE_VIDEO) {
            free(body);
            flv_close(stream);
            STITCH_FAIL("unsupported tag type %u at %u in %s", (unsigned)tag.type, (unsigned)tag_offset, segment->path);
        }

        {
            uint8 frame_type, packet_type;
            stitch_frame frame;

            if (body_size < 5) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("truncated video tag at %u in %s", (unsigned)tag_offset, segment->path);
            }
            if (body[0] & 0x80) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("extended video codecs are not supported in %s", segment->path);
            }
            if ((body[0] & 0x0F) != FLV_VIDEO_TAG_CODEC_AVC) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("non AVC video data in %s", segment->path);
            }
            frame_type = (uint8)((body[0] >> 4) & 0x07);
            packet_type = (uint8)(body[1] & 0x0F);

            if (packet_type == FLV_AVC_PACKET_TYPE_SEQUENCE_HEADER) {
                if (have_avcc) {
                    free(body);
                    flv_close(stream);
                    STITCH_FAIL("multiple AVC sequence headers in %s", segment->path);
                }
                if (have_media) {
                    free(body);
                    flv_close(stream);
                    STITCH_FAIL("AVC sequence header is after media data in %s", segment->path);
                }
                if (body_size < 6) {
                    free(body);
                    flv_close(stream);
                    STITCH_FAIL("truncated AVC sequence header in %s", segment->path);
                }
                if (segment->codec.avcc == NULL) {
                    result = parse_avcc(&segment->codec, body + 5, body_size - 5, (uint32)tag_offset);
                    if (result != OK) {
                        free(body);
                        flv_close(stream);
                        return result;
                    }
                }
                have_avcc = 1;
                continue;
            }
            if (!have_avcc) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("media data before AVC sequence header in %s", segment->path);
            }
            if (packet_type == FLV_AVC_PACKET_TYPE_SEQUENCE_END) {
                continue;
            }
            if (packet_type != FLV_AVC_PACKET_TYPE_NALU) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("unsupported AVC packet type %u in %s", (unsigned)packet_type, segment->path);
            }
            if (frame_type == 0 || frame_type > 5) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("invalid video frame type in %s", segment->path);
            }
            if (have_media && timestamp < segment->first_media_timestamp) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("video timestamps go before the first media tag in %s", segment->path);
            }
            if (!have_media) {
                segment->first_media_timestamp = timestamp;
            }

            memset(&frame, 0, sizeof(frame));
            frame.local_dts = timestamp - segment->first_media_timestamp;
            frame.composition_offset = read_composition_offset(body + 2);
            frame.body_offset = (file_offset_t)(tag_offset + FLV_TAG_SIZE);
            frame.source_body_size = body_size;

            {
                byte * out;
                size_t out_capacity;
                uint32 out_size;
                uint8 has_idr;

                out_capacity = (size_t)body_size * 2 + 1024;
                out = (byte *)malloc(out_capacity);
                if (out == NULL) {
                    free(body);
                    flv_close(stream);
                    STITCH_FAIL("memory allocation error");
                }
                status = rewrite_media_body(&segment->codec, body, body_size, out, out_capacity, &out_size, &has_idr, (uint32)tag_offset);
                free(out);
                if (status != 1) {
                    free(body);
                    flv_close(stream);
                    if (status == STITCH_ERROR) {
                        return STITCH_ERROR;
                    }
                    STITCH_FAIL("invalid media data at %u in %s", (unsigned)tag_offset, segment->path);
                }
                frame.output_body_size = out_size;
                frame.has_idr = has_idr;
            }

            if (!segment_add_frame(segment, &frame)) {
                free(body);
                flv_close(stream);
                STITCH_FAIL("memory allocation error");
            }
            have_media = 1;
        }
    }

    free(body);
    flv_close(stream);

    if (!have_avcc) {
        STITCH_FAIL("%s does not contain an AVC sequence header", segment->path);
    }
    if (!have_media) {
        STITCH_FAIL("%s does not contain any video media data", segment->path);
    }
    if (!segment->frames[0].has_idr) {
        STITCH_FAIL("first access unit of %s does not contain an IDR picture", segment->path);
    }
    if (probe) {
        result = validate_segment_times(segment);
        segment->frame_count = 0;
        return result;
    }
    return OK;
}

/* check time constraints after the identifiers are assigned */
static int validate_segment_times(stitch_segment * segment) {
    uint32 i, previous;
    previous = 0;
    for (i = 0; i < segment->frame_count; i++) {
        stitch_frame * frame;
        sint64 relative_pts;
        frame = &segment->frames[i];
        if (i > 0 && frame->local_dts < previous) {
            STITCH_FAIL("decreasing DTS inside %s", segment->path);
        }
        previous = frame->local_dts;
        if (frame->local_dts >= segment->duration_ms) {
            STITCH_FAIL("DTS %u outside the declared duration of %s", (unsigned)frame->local_dts, segment->path);
        }
        relative_pts = (sint64)frame->local_dts + (sint64)frame->composition_offset;
        if (relative_pts < 0 || relative_pts >= (sint64)segment->duration_ms) {
            STITCH_FAIL("composition time outside the declared duration of %s", segment->path);
        }
    }
    return OK;
}

/*------------------------------------------------------------------------------
    manifest parsing
------------------------------------------------------------------------------*/

static void free_segment(stitch_segment * segment) {
    uint32 i;
    free(segment->path);
    segment->path = NULL;
    for (i = 0; i < segment->codec.sps_count; i++) {
        free(segment->codec.sps[i].nal);
    }
    free(segment->codec.sps);
    for (i = 0; i < segment->codec.pps_count; i++) {
        free(segment->codec.pps[i].nal);
    }
    free(segment->codec.pps);
    free(segment->codec.avcc);
    free(segment->frames);
    memset(&segment->codec, 0, sizeof(segment->codec));
    segment->frames = NULL;
    segment->frame_count = 0;
    segment->frame_capacity = 0;
}

static void free_manifest(stitch_manifest * manifest) {
    uint32 i;
    for (i = 0; i < manifest->count; i++) {
        free_segment(&manifest->segments[i]);
    }
    free(manifest->segments);
    manifest->segments = NULL;
    manifest->count = 0;
    manifest->capacity = 0;
}

static int manifest_add(stitch_manifest * manifest) {
    if (manifest->count == manifest->capacity) {
        uint32 capacity;
        stitch_segment * segments;
        capacity = manifest->capacity == 0 ? 8 : manifest->capacity * 2;
        segments = (stitch_segment *)realloc(manifest->segments, capacity * sizeof(stitch_segment));
        if (segments == NULL) {
            return 0;
        }
        memset(segments + manifest->capacity, 0, (capacity - manifest->capacity) * sizeof(stitch_segment));
        manifest->segments = segments;
        manifest->capacity = capacity;
    }
    manifest->count++;
    return 1;
}

static int parse_manifest(const char * path, stitch_manifest * manifest) {
    FILE * file;
    char line[8192];
    uint32 line_number;

    file = fopen(path, "rb");
    if (file == NULL) {
        STITCH_FAIL("cannot open manifest %s", path);
    }

    line_number = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        char * tab;
        char * end;
        unsigned long duration;
        size_t length;

        line_number++;
        length = strlen(line);
        if (length == 0) {
            continue;
        }
        if (line[length - 1] != '\n' && !feof(file)) {
            fclose(file);
            STITCH_FAIL("manifest line %u is too long", (unsigned)line_number);
        }
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
            line[--length] = '\0';
        }
        if (length == 0) {
            continue;
        }

        tab = strchr(line, '\t');
        if (tab == NULL || tab == line || strchr(tab + 1, '\t') != NULL) {
            fclose(file);
            STITCH_FAIL("invalid manifest line %u", (unsigned)line_number);
        }
        *tab = '\0';
        end = NULL;
        duration = strtoul(tab + 1, &end, 10);
        if (end == NULL || *end != '\0' || tab[1] == '\0') {
            fclose(file);
            STITCH_FAIL("invalid duration on manifest line %u", (unsigned)line_number);
        }
        if (duration == 0 || duration > 0xFFFFFFFFUL) {
            fclose(file);
            STITCH_FAIL("invalid duration on manifest line %u", (unsigned)line_number);
        }
        if (manifest->count >= STITCH_MAX_SEGMENTS) {
            fclose(file);
            STITCH_FAIL("too many input files");
        }
        if (!manifest_add(manifest)) {
            fclose(file);
            STITCH_FAIL("memory allocation error");
        }
        manifest->segments[manifest->count - 1].path = (char *)malloc(strlen(line) + 1);
        if (manifest->segments[manifest->count - 1].path == NULL) {
            fclose(file);
            STITCH_FAIL("memory allocation error");
        }
        strcpy(manifest->segments[manifest->count - 1].path, line);
        manifest->segments[manifest->count - 1].duration_ms = (uint32)duration;
    }

    fclose(file);
    if (manifest->count == 0) {
        STITCH_FAIL("manifest %s contains no input file", path);
    }
    return OK;
}

/*------------------------------------------------------------------------------
    parameter set assignment
------------------------------------------------------------------------------*/

static int compare_sps_ids(const void * a, const void * b) {
    const stitch_sps * sa = (const stitch_sps *)a;
    const stitch_sps * sb = (const stitch_sps *)b;
    if (sa->info.id < sb->info.id) return -1;
    if (sa->info.id > sb->info.id) return 1;
    return 0;
}

static int compare_pps_ids(const void * a, const void * b) {
    const stitch_pps * sa = (const stitch_pps *)a;
    const stitch_pps * sb = (const stitch_pps *)b;
    if (sa->info.id < sb->info.id) return -1;
    if (sa->info.id > sb->info.id) return 1;
    return 0;
}

/*------------------------------------------------------------------------------
    avcC merging
------------------------------------------------------------------------------*/

static int build_merged_avcc(stitch_manifest * manifest, byte * out, size_t out_capacity, size_t * out_size) {
    size_t position;
    uint32 i, s, p;
    uint32 total_sps, total_pps;

    total_sps = 0;
    total_pps = 0;
    for (i = 0; i < manifest->count; i++) {
        total_sps += manifest->segments[i].codec.sps_count;
        total_pps += manifest->segments[i].codec.pps_count;
    }
    if (total_sps > STITCH_MAX_SPS) {
        STITCH_FAIL("too many SPS parameter sets (%u, at most %u)", (unsigned)total_sps, (unsigned)STITCH_MAX_SPS);
    }
    if (total_pps > STITCH_MAX_PPS) {
        STITCH_FAIL("too many PPS parameter sets (%u, at most %u)", (unsigned)total_pps, (unsigned)STITCH_MAX_PPS);
    }
    if (total_pps == 0) {
        STITCH_FAIL("no PPS parameter set found");
    }

    position = 0;
    if (position + 6 > out_capacity) {
        STITCH_FAIL("merged AVC decoder configuration is too large");
    }
    out[position++] = 1;
    out[position++] = manifest->segments[0].codec.profile;
    out[position++] = manifest->segments[0].codec.compatibility;
    out[position++] = manifest->segments[0].codec.level;
    out[position++] = 0xFC | 0x03; /* lengthSizeMinusOne == 3 */
    out[position++] = (byte)(0xE0 | total_sps);

    for (i = 0; i < manifest->count; i++) {
        stitch_codec * codec = &manifest->segments[i].codec;
        for (s = 0; s < codec->sps_count; s++) {
            byte * nal;
            size_t nal_size;
            size_t cap;
            cap = codec->sps[s].size * 2 + 64;
            nal = (byte *)malloc(cap);
            if (nal == NULL) {
                STITCH_FAIL("memory allocation error");
            }
            if (!rewrite_param_set(codec->sps[s].nal, codec->sps[s].size, 1, codec->sps[s].new_id, 0, nal, cap, &nal_size)) {
                free(nal);
                STITCH_FAIL("unable to rewrite SPS");
            }
            if (nal_size > 0xFFFF) {
                free(nal);
                STITCH_FAIL("SPS is too large");
            }
            if (position + 2 + nal_size > out_capacity) {
                free(nal);
                STITCH_FAIL("merged AVC decoder configuration is too large");
            }
            out[position++] = (byte)(nal_size >> 8);
            out[position++] = (byte)nal_size;
            memcpy(out + position, nal, nal_size);
            position += nal_size;
            free(nal);
        }
    }

    if (position + 1 > out_capacity) {
        STITCH_FAIL("merged AVC decoder configuration is too large");
    }
    out[position++] = (byte)total_pps;

    for (i = 0; i < manifest->count; i++) {
        stitch_codec * codec = &manifest->segments[i].codec;
        for (p = 0; p < codec->pps_count; p++) {
            byte * nal;
            size_t nal_size;
            size_t cap;
            stitch_sps * sps;
            uint32 new_sps_id;
            sps = find_sps(codec, codec->pps[p].info.sps_id);
            if (sps == NULL) {
                STITCH_FAIL("PPS references an unknown SPS");
            }
            new_sps_id = sps->new_id;
            cap = codec->pps[p].size * 2 + 64;
            nal = (byte *)malloc(cap);
            if (nal == NULL) {
                STITCH_FAIL("memory allocation error");
            }
            if (!rewrite_param_set(codec->pps[p].nal, codec->pps[p].size, 0, codec->pps[p].new_id, new_sps_id, nal, cap, &nal_size)) {
                free(nal);
                STITCH_FAIL("unable to rewrite PPS");
            }
            if (nal_size > 0xFFFF) {
                free(nal);
                STITCH_FAIL("PPS is too large");
            }
            if (position + 2 + nal_size > out_capacity) {
                free(nal);
                STITCH_FAIL("merged AVC decoder configuration is too large");
            }
            out[position++] = (byte)(nal_size >> 8);
            out[position++] = (byte)nal_size;
            memcpy(out + position, nal, nal_size);
            position += nal_size;
            free(nal);
        }
    }

    *out_size = position;
    return OK;
}

/*------------------------------------------------------------------------------
    output writing helpers
------------------------------------------------------------------------------*/

/* write a tag header; returns the file offset of the tag header */
static int write_tag_header(FILE * out, uint8 type, uint32 body_size, uint32 timestamp) {
    flv_tag tag;

    if (body_size > 0xFFFFFFUL || timestamp > 0xFFFFFFFFUL) {
        return 0;
    }
    tag.type = type;
    tag.body_length = uint32_to_uint24_be(body_size);
    flv_tag_set_timestamp(&tag, timestamp);
    tag.stream_id = uint32_to_uint24_be(0);
    return flv_write_tag(out, &tag) == 1;
}

/* write the previous tag size following a tag body */
static int write_prev_tag_size(FILE * out, uint32 body_size) {
    uint32_be prev_value;

    prev_value = swap_uint32(body_size + FLV_TAG_SIZE);
    return fwrite(&prev_value, sizeof(uint32_be), 1, out) == 1;
}

/* write a complete tag with an in-memory body */
static int write_tag(FILE * out, uint8 type, uint32 body_size, uint32 timestamp, const byte * body) {
    if (!write_tag_header(out, type, body_size, timestamp)) {
        return 0;
    }
    if (body_size > 0 && body != NULL) {
        if (fwrite(body, 1, body_size, out) < body_size) {
            return 0;
        }
    }
    return write_prev_tag_size(out, body_size);
}

/*------------------------------------------------------------------------------
    metadata generation
------------------------------------------------------------------------------*/

typedef struct __stitch_output {
    uint8 has_trailing_idr;
    uint32 last_media_dts;
    number64 last_keyframe_time;
    file_offset_t meta_tag_size;
    file_offset_t avcc_tag_size;
    uint64 media_tag_total;
    uint64 file_size;
    uint64 data_size;
    uint64 video_size;
    uint32 total_duration_ms;
    uint32 media_frames;
    uint32 keyframes;
    uint32 width;
    uint32 height;
} stitch_output;

/* forward declarations for the size dependent metadata computation */
static int build_metadata(stitch_manifest * manifest, const stitch_output * stats, amf_data ** name_out, amf_data ** data_out, uint32 * keyframe_positions, number64 * keyframe_times) {
    amf_data * name;
    amf_data * data;
    amf_data * keyframes;
    amf_data * times;
    amf_data * positions;
    uint32 i;

    (void)manifest;
    name = amf_str("onMetaData");
    data = amf_associative_array_new();
    if (name == NULL || data == NULL) {
        amf_data_free(name);
        amf_data_free(data);
        return 0;
    }

    amf_associative_array_add(data, "hasMetadata", amf_boolean_new(1));
    amf_associative_array_add(data, "hasVideo", amf_boolean_new(1));
    amf_associative_array_add(data, "hasAudio", amf_boolean_new(0));
    amf_associative_array_add(data, "duration", amf_number_new((number64)stats->total_duration_ms / 1000.0));
    amf_associative_array_add(data, "lasttimestamp", amf_number_new((number64)stats->last_media_dts / 1000.0));
    amf_associative_array_add(data, "lastkeyframetimestamp", amf_number_new(stats->last_keyframe_time));
    amf_associative_array_add(data, "width", amf_number_new(stats->width));
    amf_associative_array_add(data, "height", amf_number_new(stats->height));
    amf_associative_array_add(data, "videodatarate", amf_number_new(stats->total_duration_ms > 0 ? ((number64)stats->video_size / 1024.0 * 8.0) / ((number64)stats->total_duration_ms / 1000.0) : 0.0));
    amf_associative_array_add(data, "framerate", amf_number_new(stats->total_duration_ms > 0 ? (number64)stats->media_frames / ((number64)stats->total_duration_ms / 1000.0) : 0.0));
    amf_associative_array_add(data, "videocodecid", amf_number_new(FLV_VIDEO_TAG_CODEC_AVC));
    amf_associative_array_add(data, "filesize", amf_number_new((number64)stats->file_size));
    amf_associative_array_add(data, "videosize", amf_number_new((number64)stats->video_size));
    amf_associative_array_add(data, "datasize", amf_number_new((number64)stats->data_size));
    amf_associative_array_add(data, "metadatacreator", amf_str(PACKAGE_STRING));
    amf_associative_array_add(data, "metadatadate", amf_date_new((number64)time(NULL) * 1000, 0));
    amf_associative_array_add(data, "canSeekToEnd", amf_boolean_new(stats->has_trailing_idr ? 1 : 0));
    amf_associative_array_add(data, "hasCuePoints", amf_boolean_new(0));
    amf_associative_array_add(data, "cuePoints", amf_array_new());
    amf_associative_array_add(data, "hasKeyframes", amf_boolean_new(stats->keyframes > 0));

    keyframes = amf_object_new();
    times = amf_array_new();
    positions = amf_array_new();
    if (keyframes == NULL || times == NULL || positions == NULL) {
        amf_data_free(keyframes);
        amf_data_free(times);
        amf_data_free(positions);
        amf_data_free(name);
        amf_data_free(data);
        return 0;
    }
    for (i = 0; i < stats->keyframes; i++) {
        amf_array_push(times, amf_number_new(keyframe_times[i]));
        amf_array_push(positions, amf_number_new((number64)keyframe_positions[i]));
    }
    amf_associative_array_add(keyframes, "times", times);
    amf_associative_array_add(keyframes, "filepositions", positions);
    amf_associative_array_add(data, "keyframes", keyframes);

    *name_out = name;
    *data_out = data;
    return 1;
}

/*------------------------------------------------------------------------------
    second pass: write the stitched file
------------------------------------------------------------------------------*/

static int copy_rewritten_body(stitch_codec * codec, const stitch_segment * segment, const stitch_frame * frame, byte * out, size_t out_capacity, uint32 * out_size) {
    FILE * file;
    byte * body;
    uint8 has_idr;
    int result;

    file = fopen(segment->path, "rb");
    if (file == NULL) {
        return -1;
    }
    body = (byte *)malloc(frame->source_body_size);
    if (body == NULL) {
        fclose(file);
        return -1;
    }
    if (lfs_fseek(file, frame->body_offset, SEEK_SET) != 0
    || fread(body, 1, frame->source_body_size, file) != frame->source_body_size) {
        free(body);
        fclose(file);
        return -1;
    }
    fclose(file);

    result = rewrite_media_body(codec, body, frame->source_body_size, out, out_capacity, out_size, &has_idr, 0);
    free(body);
    if (result != 1) {
        return result;
    }
    if (*out_size != frame->output_body_size || has_idr != frame->has_idr) {
        return -1;
    }
    return 1;
}

/*------------------------------------------------------------------------------
    main entry point
------------------------------------------------------------------------------*/

int stitch_flv(const flvmeta_opts * options) {
    stitch_manifest manifest;
    stitch_output stats;
    byte * merged_avcc;
    size_t merged_avcc_size;
    amf_data * metadata_name;
    amf_data * metadata_data;
    uint32 * keyframe_positions;
    number64 * keyframe_times;
    uint32 total_sps, total_pps;
    uint32 keyframe_count;
    uint32 i, j;
    uint64 cumulative;
    int result;
    FILE * temp_file;
    file_offset_t meta_body_size;
    file_offset_t meta_tag_size;
    file_offset_t avcc_tag_size;
    static const byte video_sequence_header[5] = { 0x17, 0x00, 0x00, 0x00, 0x00 };

    memset(&manifest, 0, sizeof(manifest));
    memset(&stats, 0, sizeof(stats));
    metadata_name = NULL;
    metadata_data = NULL;
    merged_avcc = NULL;
    keyframe_positions = NULL;
    keyframe_times = NULL;

    result = parse_manifest(options->input_file, &manifest);
    if (result != OK) {
        free_manifest(&manifest);
        return result;
    }

    /* first pass: read the parameter sets and validate the media */
    for (i = 0; i < manifest.count; i++) {
        result = scan_segment(&manifest.segments[i], 1);
        if (result != OK) {
            free_manifest(&manifest);
            return result;
        }
    }

    /* validate cross segment consistency */
    for (i = 1; i < manifest.count; i++) {
        stitch_codec * base = &manifest.segments[0].codec;
        stitch_codec * codec = &manifest.segments[i].codec;
        if (codec->profile != base->profile
        || codec->compatibility != base->compatibility
        || codec->level != base->level) {
            STITCH_FAIL_MSG("%s has incompatible AVC profile/compatibility/level", manifest.segments[i].path);
            free_manifest(&manifest);
            return STITCH_ERROR;
        }
        if (codec->sps[0].info.width != base->sps[0].info.width
        || codec->sps[0].info.height != base->sps[0].info.height) {
            STITCH_FAIL_MSG("%s has incompatible visible dimensions", manifest.segments[i].path);
            free_manifest(&manifest);
            return STITCH_ERROR;
        }
    }

    /* assign new parameter set ids, in manifest and original id order */
    total_sps = 0;
    total_pps = 0;
    for (i = 0; i < manifest.count; i++) {
        stitch_codec * codec = &manifest.segments[i].codec;
        if (codec->sps_count > 0) {
            qsort(codec->sps, codec->sps_count, sizeof(stitch_sps), compare_sps_ids);
        }
        if (codec->pps_count > 0) {
            qsort(codec->pps, codec->pps_count, sizeof(stitch_pps), compare_pps_ids);
        }
        for (j = 0; j < codec->sps_count; j++) {
            codec->sps[j].new_id = total_sps++;
        }
        for (j = 0; j < codec->pps_count; j++) {
            codec->pps[j].new_id = total_pps++;
        }
    }
    if (total_sps > STITCH_MAX_SPS) {
        free_manifest(&manifest);
        STITCH_FAIL("too many SPS parameter sets (%u, at most %u)", (unsigned)total_sps, (unsigned)STITCH_MAX_SPS);
    }
    if (total_pps > STITCH_MAX_PPS) {
        free_manifest(&manifest);
        STITCH_FAIL("too many PPS parameter sets (%u, at most %u)", (unsigned)total_pps, (unsigned)STITCH_MAX_PPS);
    }

    /* second pass: record and size the media with the new identifiers */
    for (i = 0; i < manifest.count; i++) {
        result = scan_segment(&manifest.segments[i], 0);
        if (result != OK) {
            free_manifest(&manifest);
            return result;
        }
        result = validate_segment_times(&manifest.segments[i]);
        if (result != OK) {
            free_manifest(&manifest);
            return result;
        }
    }

    /* merged AVC decoder configuration record */
    {
        size_t capacity;
        capacity = 0;
        for (i = 0; i < manifest.count; i++) {
            capacity += (size_t)(manifest.segments[i].codec.sps_count + manifest.segments[i].codec.pps_count) * 16;
            for (j = 0; j < manifest.segments[i].codec.sps_count; j++) {
                capacity += manifest.segments[i].codec.sps[j].size * 2;
            }
            for (j = 0; j < manifest.segments[i].codec.pps_count; j++) {
                capacity += manifest.segments[i].codec.pps[j].size * 2;
            }
        }
        capacity += 64;
        merged_avcc = (byte *)malloc(capacity);
        if (merged_avcc == NULL) {
            free_manifest(&manifest);
            STITCH_FAIL("memory allocation error");
        }
        result = build_merged_avcc(&manifest, merged_avcc, capacity, &merged_avcc_size);
        if (result != OK) {
            free(merged_avcc);
            free_manifest(&manifest);
            return result;
        }
    }

    /* compute time bases and time checks */
    cumulative = 0;
    stats.total_duration_ms = 0;
    stats.media_frames = 0;
    stats.keyframes = 0;
    stats.width = manifest.segments[0].codec.sps[0].info.width;
    stats.height = manifest.segments[0].codec.sps[0].info.height;
    stats.video_size = 0;
    stats.media_tag_total = 0;
    for (i = 0; i < manifest.count; i++) {
        stitch_segment * segment = &manifest.segments[i];
        for (j = 0; j < segment->frame_count; j++) {
            uint64 output_dts = cumulative + segment->frames[j].local_dts;
            if (output_dts > 0xFFFFFFFFULL) {
                free(merged_avcc);
                free_manifest(&manifest);
                STITCH_FAIL("output timestamp does not fit in 32 bits");
            }
            stats.media_tag_total += FLV_TAG_SIZE + segment->frames[j].output_body_size + sizeof(uint32_be);
            stats.video_size += FLV_TAG_SIZE + segment->frames[j].output_body_size;
            stats.media_frames++;
            if (segment->frames[j].has_idr) {
                stats.keyframes++;
            }
        }
        cumulative += segment->duration_ms;
        if (cumulative > 0xFFFFFFFFULL) {
            free(merged_avcc);
            free_manifest(&manifest);
            STITCH_FAIL("declared duration does not fit in 32 bits");
        }
    }
    stats.total_duration_ms = (uint32)cumulative;
    {
        /* the FLV can seek to the end when the last media tag is a keyframe */
        stitch_segment * last_segment = &manifest.segments[manifest.count - 1];
        stats.has_trailing_idr = last_segment->frames[last_segment->frame_count - 1].has_idr;
    }

    /* keyframe arrays in output order */
    keyframe_count = stats.keyframes;
    keyframe_positions = (uint32 *)calloc(keyframe_count ? keyframe_count : 1, sizeof(uint32));
    keyframe_times = (number64 *)calloc(keyframe_count ? keyframe_count : 1, sizeof(number64));
    if (keyframe_positions == NULL || keyframe_times == NULL) {
        free(keyframe_positions);
        free(keyframe_times);
        free(merged_avcc);
        free_manifest(&manifest);
        STITCH_FAIL("memory allocation error");
    }

    /* determine the metadata size, which depends on the number of keyframes only */
    stats.file_size = 0;
    stats.data_size = 0;
    {
        amf_data * size_name;
        amf_data * size_data;
        if (!build_metadata(&manifest, &stats, &size_name, &size_data, keyframe_positions, keyframe_times)) {
            free(keyframe_positions);
            free(keyframe_times);
            free(merged_avcc);
            free_manifest(&manifest);
            STITCH_FAIL("memory allocation error");
        }
        meta_body_size = (file_offset_t)(amf_data_size(size_name) + amf_data_size(size_data));
        amf_data_free(size_name);
        amf_data_free(size_data);
    }

    avcc_tag_size = FLV_TAG_SIZE + sizeof(video_sequence_header) + merged_avcc_size + sizeof(uint32_be);

    /* iterate until the layout is stable; the metadata size changes with the
       magnitude of the numeric values */
    for (;;) {
        file_offset_t new_meta_tag_size;
        uint64 position;
        uint32 index;
        uint32 total_keyframes;
        file_offset_t new_meta_body_size;

        new_meta_tag_size = FLV_TAG_SIZE + meta_body_size + sizeof(uint32_be);
        position = FLV_HEADER_SIZE + sizeof(uint32_be) + new_meta_tag_size + avcc_tag_size;
        index = 0;
        cumulative = 0;
        for (i = 0; i < manifest.count; i++) {
            stitch_segment * segment = &manifest.segments[i];
            for (j = 0; j < segment->frame_count; j++) {
                if (segment->frames[j].has_idr) {
                    keyframe_positions[index] = (uint32)position;
                    keyframe_times[index] = (number64)(cumulative + segment->frames[j].local_dts) / 1000.0;
                    index++;
                }
                position += FLV_TAG_SIZE + segment->frames[j].output_body_size + sizeof(uint32_be);
            }
            cumulative += segment->duration_ms;
        }
        total_keyframes = index;

        stats.keyframes = total_keyframes;
        stats.file_size = FLV_HEADER_SIZE + sizeof(uint32_be) + new_meta_tag_size + avcc_tag_size + stats.media_tag_total;
        stats.data_size = FLV_TAG_SIZE + meta_body_size;
        {
            amf_data * size_name;
            amf_data * size_data;
            if (!build_metadata(&manifest, &stats, &size_name, &size_data, keyframe_positions, keyframe_times)) {
                free(keyframe_positions);
                free(keyframe_times);
                free(merged_avcc);
                free_manifest(&manifest);
                STITCH_FAIL("memory allocation error");
            }
            new_meta_body_size = (file_offset_t)(amf_data_size(size_name) + amf_data_size(size_data));
            amf_data_free(size_name);
            amf_data_free(size_data);
        }
        if (new_meta_body_size == meta_body_size && new_meta_tag_size == meta_tag_size) {
            break;
        }
        meta_body_size = new_meta_body_size;
        meta_tag_size = new_meta_tag_size;
        /* everything below depends on the new size; go around again */
        if (meta_tag_size > (file_offset_t)(1 << 24)) {
            free(keyframe_positions);
            free(keyframe_times);
            free(merged_avcc);
            free_manifest(&manifest);
            STITCH_FAIL("generated metadata is too large");
        }
    }
    stats.file_size = FLV_HEADER_SIZE + sizeof(uint32_be) + meta_tag_size + avcc_tag_size + stats.media_tag_total;
    stats.data_size = FLV_TAG_SIZE + meta_body_size;
    {
        stitch_segment * last_segment = &manifest.segments[manifest.count - 1];
        stats.last_media_dts = stats.total_duration_ms - last_segment->duration_ms + last_segment->frames[last_segment->frame_count - 1].local_dts;
        if (stats.keyframes > 0) {
            stats.last_keyframe_time = keyframe_times[stats.keyframes - 1];
        }
    }

    /* regenerate the metadata with the final values */
    if (!build_metadata(&manifest, &stats, &metadata_name, &metadata_data, keyframe_positions, keyframe_times)) {
        free(keyframe_positions);
        free(keyframe_times);
        free(merged_avcc);
        free_manifest(&manifest);
        STITCH_FAIL("memory allocation error");
    }
    meta_tag_size = FLV_TAG_SIZE + (file_offset_t)(amf_data_size(metadata_name) + amf_data_size(metadata_data)) + sizeof(uint32_be);

    /* write the output into a temporary file, then replace the target */
    temp_file = flvmeta_tmpfile();
    if (temp_file == NULL) {
        amf_data_free(metadata_name);
        amf_data_free(metadata_data);
        free(keyframe_positions);
        free(keyframe_times);
        free(merged_avcc);
        free_manifest(&manifest);
        return ERROR_OPEN_WRITE;
    }

    result = OK;
    {
        flv_header header;
        uint32_be zero;
        memset(&header, 0, sizeof(header));
        header.signature[0] = 'F';
        header.signature[1] = 'L';
        header.signature[2] = 'V';
        header.version = FLV_VERSION;
        header.flags = FLV_FLAG_VIDEO;
        header.offset = swap_uint32(FLV_HEADER_SIZE);
        zero = swap_uint32(0);

        if (flv_write_header(temp_file, &header) != 1
        || fwrite(&zero, sizeof(uint32_be), 1, temp_file) != 1) {
            result = ERROR_WRITE;
        }
    }

    if (result == OK) {
        size_t name_size = amf_data_size(metadata_name);
        size_t data_size = amf_data_size(metadata_data);
        if (!write_tag_header(temp_file, FLV_TAG_TYPE_META, (uint32)(name_size + data_size), 0)
        || amf_data_file_write(metadata_name, temp_file) < name_size
        || amf_data_file_write(metadata_data, temp_file) < data_size
        || !write_prev_tag_size(temp_file, (uint32)(name_size + data_size))) {
            result = ERROR_WRITE;
        }
    }

    if (result == OK) {
        byte * avcc_body;
        uint32 avcc_body_size;
        avcc_body = (byte *)malloc(sizeof(video_sequence_header) + merged_avcc_size);
        if (avcc_body == NULL) {
            result = ERROR_MEMORY;
        }
        else {
            memcpy(avcc_body, video_sequence_header, sizeof(video_sequence_header));
            memcpy(avcc_body + sizeof(video_sequence_header), merged_avcc, merged_avcc_size);
            avcc_body_size = (uint32)(sizeof(video_sequence_header) + merged_avcc_size);
            if (write_tag(temp_file, FLV_TAG_TYPE_VIDEO, avcc_body_size, 0, avcc_body) != 1) {
                result = ERROR_WRITE;
            }
            free(avcc_body);
        }
    }

    /* media tags */
    if (result == OK) {
        byte * body;
        size_t capacity;
        capacity = 1 << 16;
        body = (byte *)malloc(capacity);
        if (body == NULL) {
            result = ERROR_MEMORY;
        }
        cumulative = 0;
        for (i = 0; result == OK && i < manifest.count; i++) {
            stitch_segment * segment = &manifest.segments[i];
            for (j = 0; result == OK && j < segment->frame_count; j++) {
                uint32 out_size;
                sint32 status;
                if (segment->frames[j].output_body_size > capacity) {
                    byte * new_body = (byte *)realloc(body, segment->frames[j].output_body_size + 64);
                    if (new_body == NULL) {
                        result = ERROR_MEMORY;
                        break;
                    }
                    body = new_body;
                    capacity = segment->frames[j].output_body_size + 64;
                }
                status = copy_rewritten_body(&segment->codec, segment, &segment->frames[j], body, capacity, &out_size);
                if (status != 1) {
                    if (status == STITCH_ERROR) {
                        STITCH_FAIL_MSG("unable to rewrite media data in %s", segment->path);
                    }
                    result = STITCH_ERROR;
                    break;
                }
                if (!write_tag(temp_file, FLV_TAG_TYPE_VIDEO, out_size, (uint32)(cumulative + segment->frames[j].local_dts), body)) {
                    result = ERROR_WRITE;
                    break;
                }
            }
            cumulative += segment->duration_ms;
        }
        free(body);
    }

    /* copy temporary file into the target on success only */
    if (result == OK) {
        size_t bytes_read;
        byte buffer[4096];
        FILE * out_file;

        out_file = fopen(options->output_file, "wb");
        if (out_file == NULL) {
            result = ERROR_OPEN_WRITE;
        }
        else {
            lfs_fseek(temp_file, 0, SEEK_SET);
            while (result == OK) {
                bytes_read = fread(buffer, 1, sizeof(buffer), temp_file);
                if (bytes_read == 0) {
                    if (ferror(temp_file)) {
                        result = ERROR_WRITE;
                    }
                    break;
                }
                if (fwrite(buffer, 1, bytes_read, out_file) < bytes_read) {
                    result = ERROR_WRITE;
                }
            }
            if (fclose(out_file) != 0) {
                result = ERROR_WRITE;
            }
        }
    }

    fclose(temp_file);
    amf_data_free(metadata_name);
    amf_data_free(metadata_data);
    free(keyframe_positions);
    free(keyframe_times);
    free(merged_avcc);
    free_manifest(&manifest);
    return result;
}
