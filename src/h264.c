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
#include <stdlib.h>
#include <string.h>

#include "h264.h"

/* ------------------------------------------------------------------ */
/* NAL unit header accessors                                          */
/* ------------------------------------------------------------------ */

uint32 h264_nal_forbidden_zero_bit(const byte * nal, size_t size) {
    if (size == 0) {
        return 1;
    }
    return (nal[0] >> 7) & 1;
}

uint32 h264_nal_ref_idc(const byte * nal, size_t size) {
    if (size == 0) {
        return 0;
    }
    return (nal[0] >> 5) & 3;
}

uint32 h264_nal_type(const byte * nal, size_t size) {
    if (size == 0) {
        return 0;
    }
    return nal[0] & 31;
}

/* ------------------------------------------------------------------ */
/* EBSP / RBSP conversion (emulation prevention bytes)                */
/* ------------------------------------------------------------------ */

int h264_ebsp_to_rbsp(const byte * ebsp, size_t ebsp_size,
                      byte * rbsp, size_t rbsp_cap, size_t * rbsp_size) {
    size_t i, out;
    int zeroes;

    if (ebsp_size == 0 || rbsp_size == NULL) {
        return -1;
    }

    out = 0;
    zeroes = 0;
    for (i = 0; i < ebsp_size; i++) {
        if (zeroes >= 2 && ebsp[i] <= 3) {
            /* 00 00 must be followed by an emulation prevention 03 byte */
            if (ebsp[i] != 3) {
                return -1;
            }
            zeroes = 0;
            continue;
        }
        if (out >= rbsp_cap) {
            return -1;
        }
        rbsp[out++] = ebsp[i];
        if (ebsp[i] == 0) {
            zeroes++;
        }
        else {
            zeroes = 0;
        }
    }

    *rbsp_size = out;
    return 0;
}

int h264_rbsp_to_ebsp(const byte * rbsp, size_t rbsp_size,
                      byte * ebsp, size_t ebsp_cap, size_t * ebsp_size) {
    size_t i, out;
    int zeroes;

    if (rbsp_size == 0 || ebsp_size == NULL) {
        return -1;
    }

    out = 0;
    zeroes = 0;
    for (i = 0; i < rbsp_size; i++) {
        if (zeroes >= 2 && rbsp[i] <= 3) {
            if (out >= ebsp_cap) {
                return -1;
            }
            ebsp[out++] = 3;
            zeroes = 0;
        }
        if (out >= ebsp_cap) {
            return -1;
        }
        ebsp[out++] = rbsp[i];
        if (rbsp[i] == 0) {
            zeroes++;
        }
        else {
            zeroes = 0;
        }
    }

    *ebsp_size = out;
    return 0;
}

/* allocate an RBSP copy of an EBSP NAL unit */
static byte * rbsp_dup(const byte * nal, size_t size, size_t * rbsp_size) {
    byte * rbsp;

    rbsp = (byte *) malloc(size + 1);
    if (rbsp == NULL) {
        return NULL;
    }
    if (h264_ebsp_to_rbsp(nal, size, rbsp, size, rbsp_size) != 0) {
        free(rbsp);
        return NULL;
    }
    return rbsp;
}

/* ------------------------------------------------------------------ */
/* RBSP bit reader                                                    */
/* ------------------------------------------------------------------ */

typedef struct __rbsp_reader {
    const byte * data;
    size_t size;
    size_t bitpos;
} rbsp_reader;

static void rr_init(rbsp_reader * r, const byte * data, size_t size) {
    r->data = data;
    r->size = size;
    r->bitpos = 0;
}

static int rr_bit(rbsp_reader * r) {
    size_t bytepos;
    if (r->bitpos >= r->size * 8) {
        return -1;
    }
    bytepos = r->bitpos >> 3;
    return (r->data[bytepos] >> (7 - (r->bitpos & 7))) & 1;
}

static int rr_bits(rbsp_reader * r, uint32 n, uint32 * value) {
    uint32 v;
    uint32 i;
    int bit;

    if (n > 32) {
        return -1;
    }
    v = 0;
    for (i = 0; i < n; i++) {
        bit = rr_bit(r);
        if (bit < 0) {
            return -1;
        }
        r->bitpos++;
        v = (v << 1) | (uint32)bit;
    }
    *value = v;
    return 0;
}

static int rr_ue(rbsp_reader * r, uint32 * value) {
    uint32 zeros;
    uint32 suffix;
    int bit;

    zeros = 0;
    for (;;) {
        bit = rr_bit(r);
        if (bit < 0) {
            return -1;
        }
        r->bitpos++;
        if (bit == 1) {
            break;
        }
        zeros++;
        if (zeros > 31) {
            return -1;
        }
    }
    if (zeros == 0) {
        *value = 0;
        return 0;
    }
    if (rr_bits(r, zeros, &suffix) != 0) {
        return -1;
    }
    *value = ((uint32)1 << zeros) - 1 + suffix;
    return 0;
}

static int rr_se(rbsp_reader * r, sint32 * value) {
    uint32 ue;
    if (rr_ue(r, &ue) != 0) {
        return -1;
    }
    if (ue & 1) {
        *value = (sint32)((ue + 1) >> 1);
    }
    else {
        *value = -(sint32)(ue >> 1);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* RBSP bit writer                                                    */
/* ------------------------------------------------------------------ */

typedef struct __rbsp_writer {
    byte * data;
    size_t cap;
    size_t bitpos;
} rbsp_writer;

static void rw_init(rbsp_writer * w, byte * data, size_t cap) {
    w->data = data;
    w->cap = cap;
    w->bitpos = 0;
}

static int rw_bit(rbsp_writer * w, int bit) {
    size_t bytepos;
    if (w->bitpos >= w->cap * 8) {
        return -1;
    }
    bytepos = w->bitpos >> 3;
    if ((w->bitpos & 7) == 0) {
        w->data[bytepos] = 0;
    }
    if (bit & 1) {
        w->data[bytepos] |= (byte)(1 << (7 - (w->bitpos & 7)));
    }
    w->bitpos++;
    return 0;
}

static int rw_bits(rbsp_writer * w, uint32 value, uint32 n) {
    int i;
    if (n > 32) {
        return -1;
    }
    for (i = (int)n - 1; i >= 0; i--) {
        if (rw_bit(w, (value >> i) & 1) != 0) {
            return -1;
        }
    }
    return 0;
}

static int rw_ue(rbsp_writer * w, uint32 value) {
    uint32 code;
    uint32 bits;
    uint32 i;

    if (value > 0x7FFFFFFFUL) {
        return -1;
    }
    code = value + 1;
    bits = 0;
    while (((uint32)1 << bits) <= code && bits < 32) {
        bits++;
    }
    for (i = 0; i < bits - 1; i++) {
        if (rw_bit(w, 0) != 0) {
            return -1;
        }
    }
    return rw_bits(w, code, bits);
}

/* rbsp_trailing_bits(): one stop bit, then zeroes up to the byte boundary */
static int rw_trailing(rbsp_writer * w) {
    if (rw_bit(w, 1) != 0) {
        return -1;
    }
    while ((w->bitpos & 7) != 0) {
        if (rw_bit(w, 0) != 0) {
            return -1;
        }
    }
    return 0;
}

/*
    Locate the boundary between the RBSP payload and rbsp_trailing_bits,
    i.e. the MSB-first stream index of the stop bit. The last byte must
    hold the stop bit followed only by alignment zero bits.
*/
static int rbsp_payload_bit_length(const byte * rbsp, size_t rbsp_size,
                                   size_t * payload_bits) {
    byte last;
    int lsb_top;

    if (rbsp_size == 0) {
        return -1;
    }
    last = rbsp[rbsp_size - 1];
    if (last == 0) {
        return -1;
    }
    /* the stop bit is the lowest-positioned set bit in the last byte;
       every bit below it is an rbsp alignment zero by construction */
    lsb_top = 0;
    while ((last & (1 << lsb_top)) == 0) {
        lsb_top++;
        if (lsb_top > 7) {
            return -1;
        }
    }
    /* stream index of the stop bit = number of bits preceding it */
    *payload_bits = (rbsp_size - 1) * 8 + (size_t)(7 - lsb_top);
    return 0;
}

int h264_rbsp_check_trailing_bits(const byte * rbsp, size_t rbsp_size) {
    size_t payload_bits;
    return rbsp_payload_bit_length(rbsp, rbsp_size, &payload_bits);
}

/* ------------------------------------------------------------------ */
/* SPS parsing                                                        */
/* ------------------------------------------------------------------ */

int h264_parse_sps(const byte * nal, size_t size, h264_sps_info * info) {
    static const uint32 high_profiles[] = {
        100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135
    };
    byte * rbsp;
    size_t rbsp_size;
    rbsp_reader r;
    uint32 profile, constraints, level, sps_id;
    uint32 value, crop_flag, left, right, top, bottom;
    uint32 i;
    int is_high_profile;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0
        || h264_nal_type(nal, size) != H264_NAL_SPS) {
        return -1;
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }

    result = -1;
    rr_init(&r, rbsp, rbsp_size);
    if (rr_bits(&r, 8, &value) != 0
        || rr_bits(&r, 8, &profile) != 0
        || rr_bits(&r, 8, &constraints) != 0
        || rr_bits(&r, 8, &level) != 0
        || rr_ue(&r, &sps_id) != 0) {
        goto done;
    }
    if (sps_id > H264_MAX_SPS_ID) {
        goto done;
    }

    is_high_profile = 0;
    for (i = 0; i < sizeof(high_profiles) / sizeof(high_profiles[0]); i++) {
        if (profile == high_profiles[i]) {
            is_high_profile = 1;
            break;
        }
    }
    /* supported inputs are single-layer progressive Baseline streams */
    if (is_high_profile) {
        goto done;
    }

    {
        uint32 log2_max_frame_num, poc_type, log2_max_poc_lsb, max_ref;
        uint32 gaps, width_minus1, height_minus1, frame_mbs_only;
        uint32 direct_flag;

        if (rr_ue(&r, &log2_max_frame_num) != 0
            || log2_max_frame_num > 12
            || rr_ue(&r, &poc_type) != 0
            || poc_type > 2) {
            goto done;
        }
        log2_max_poc_lsb = 0;
        if (poc_type == 0) {
            if (rr_ue(&r, &log2_max_poc_lsb) != 0
                || log2_max_poc_lsb > 12) {
                goto done;
            }
        }
        else if (poc_type == 1) {
            uint32 always_zero, cycle_count;
            sint32 se_value;
            if (rr_bits(&r, 1, &always_zero) != 0
                || rr_se(&r, &se_value) != 0
                || rr_se(&r, &se_value) != 0
                || rr_ue(&r, &cycle_count) != 0) {
                goto done;
            }
            if (cycle_count > 255) {
                goto done;
            }
            for (i = 0; i < cycle_count; i++) {
                if (rr_se(&r, &se_value) != 0) {
                    goto done;
                }
            }
        }
        if (rr_ue(&r, &max_ref) != 0 || max_ref > H264_MAX_PPS_ID
            || rr_bits(&r, 1, &gaps) != 0
            || rr_ue(&r, &width_minus1) != 0
            || rr_ue(&r, &height_minus1) != 0
            || rr_bits(&r, 1, &frame_mbs_only) != 0) {
            goto done;
        }
        if (frame_mbs_only == 0) {
            /* mbaff interlaced frames are out of scope */
            goto done;
        }
        if (rr_bits(&r, 1, &direct_flag) != 0
            || rr_bits(&r, 1, &crop_flag) != 0) {
            goto done;
        }

        left = right = top = bottom = 0;
        if (crop_flag) {
            if (rr_ue(&r, &left) != 0 || rr_ue(&r, &right) != 0
                || rr_ue(&r, &top) != 0 || rr_ue(&r, &bottom) != 0) {
                goto done;
            }
            if (left > 0x7FFFFFFFUL || right > 0x7FFFFFFFUL
                || top > 0x7FFFFFFFUL || bottom > 0x7FFFFFFFUL) {
                goto done;
            }
        }

        memset(info, 0, sizeof(*info));
        info->profile_idc = profile;
        info->constraint_flags = constraints;
        info->level_idc = level;
        info->sps_id = sps_id;
        info->log2_max_frame_num_minus4 = log2_max_frame_num;
        info->pic_order_cnt_type = poc_type;
        info->log2_max_pic_order_cnt_lsb_minus4 = log2_max_poc_lsb;
        info->frame_mbs_only_flag = frame_mbs_only;
        info->width_in_mbs = width_minus1 + 1;
        info->height_in_map_units = height_minus1 + 1;
        info->visible_width = info->width_in_mbs * 16
            - 2 * (left + right);
        info->visible_height = info->height_in_map_units * 16
            - 2 * (top + bottom);
        if (info->visible_width == 0 || info->visible_height == 0
            || 2 * (left + right) >= info->width_in_mbs * 16
            || 2 * (top + bottom) >= info->height_in_map_units * 16) {
            goto done;
        }
        result = 0;
    }

done:
    free(rbsp);
    return result;
}

/* ------------------------------------------------------------------ */
/* IDR no_output_of_prior_pics_flag                                   */
/* ------------------------------------------------------------------ */

int h264_idr_no_output_of_prior_pics(const byte * nal, size_t size,
                                     const h264_sps_info * sps) {
    byte * rbsp;
    size_t rbsp_size;
    rbsp_reader r;
    uint32 value, no_output, long_term;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0
        || h264_nal_type(nal, size) != H264_NAL_CODED_SLICE_IDR) {
        return -1;
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }

    result = -1;
    rr_init(&r, rbsp, rbsp_size);
    /* nal_unit_header, first_mb_in_slice, slice_type, pic_parameter_set_id */
    if (rr_bits(&r, 8, &value) != 0
        || rr_ue(&r, &value) != 0
        || rr_ue(&r, &value) != 0
        || rr_ue(&r, &value) != 0
        || value > H264_MAX_PPS_ID) {
        goto done;
    }
    /* frame_num */
    if (rr_bits(&r, 4 + sps->log2_max_frame_num_minus4, &value) != 0) {
        goto done;
    }
    /* idr_pic_id */
    if (rr_ue(&r, &value) != 0) {
        goto done;
    }
    if (sps->pic_order_cnt_type == 0) {
        if (rr_bits(&r, 4 + sps->log2_max_pic_order_cnt_lsb_minus4,
                    &value) != 0) {
            goto done;
        }
    }
    else if (sps->pic_order_cnt_type == 1) {
        uint32 always_zero;
        sint32 se_value;
        if (rr_bits(&r, 1, &always_zero) != 0) {
            goto done;
        }
        if (always_zero == 0) {
            if (rr_se(&r, &se_value) != 0) {
                goto done;
            }
        }
    }

    /* dec_ref_pic_marking() for an IDR picture */
    if (rr_bits(&r, 1, &no_output) != 0
        || rr_bits(&r, 1, &long_term) != 0) {
        goto done;
    }
    result = (int)no_output;

done:
    free(rbsp);
    return result;
}

/* ------------------------------------------------------------------ */
/* Non-VCL NAL unit validation                                        */
/* ------------------------------------------------------------------ */

static int validate_aud(const byte * rbsp, size_t rbsp_size) {
    rbsp_reader r;
    uint32 nal_header, primary_pic_type;

    rr_init(&r, rbsp, rbsp_size);
    if (rr_bits(&r, 8, &nal_header) != 0
        || rr_bits(&r, 3, &primary_pic_type) != 0) {
        return -1;
    }
    if (primary_pic_type > 7) {
        return -1;
    }
    if (h264_rbsp_check_trailing_bits(rbsp, rbsp_size) != 0) {
        return -1;
    }
    return 0;
}

static int validate_filler(const byte * rbsp, size_t rbsp_size) {
    size_t i;

    if (rbsp_size < 2) {
        return -1;
    }
    for (i = 1; i + 1 < rbsp_size; i++) {
        if (rbsp[i] != 0xFF) {
            return -1;
        }
    }
    /* last byte holds the stop bit with only alignment zeroes below */
    if (rbsp[rbsp_size - 1] != 0x80) {
        return -1;
    }
    return 0;
}

static int validate_sei(const byte * rbsp, size_t rbsp_size) {
    size_t payload_bits;
    rbsp_reader r;
    uint32 payload_type, payload_size;
    uint32 byte_value;

    if (rbsp_payload_bit_length(rbsp, rbsp_size, &payload_bits) != 0) {
        return -1;
    }

    rr_init(&r, rbsp, rbsp_size);
    if (rr_bits(&r, 8, &byte_value) != 0) {
        return -1;
    }

    while (r.bitpos < payload_bits) {
        uint32 i;

        /* the remainder up to the stop bit must be alignment zero bits */
        if (payload_bits - r.bitpos < 8) {
            while (r.bitpos < payload_bits) {
                int bit = rr_bit(&r);
                if (bit != 0) {
                    return -1;
                }
                r.bitpos++;
            }
            break;
        }

        payload_type = 0;
        do {
            if (rr_bits(&r, 8, &byte_value) != 0
                || r.bitpos > payload_bits) {
                return -1;
            }
            payload_type += byte_value;
        } while (byte_value == 0xFF);

        payload_size = 0;
        do {
            if (rr_bits(&r, 8, &byte_value) != 0
                || r.bitpos > payload_bits) {
                return -1;
            }
            payload_size += byte_value;
        } while (byte_value == 0xFF);

        /* only user_data_unregistered SEI messages are supported */
        if (payload_type != H264_SEI_USER_DATA_UNREGISTERED) {
            return -1;
        }
        if (payload_size < 16) {
            /* user data unregistered must carry a UUID */
            return -1;
        }
        for (i = 0; i < payload_size; i++) {
            if (rr_bits(&r, 8, &byte_value) != 0
                || r.bitpos > payload_bits) {
                return -1;
            }
        }
    }

    if (r.bitpos > payload_bits) {
        return -1;
    }
    /* alignment zero bits may separate the last message from the stop bit */
    while (r.bitpos < payload_bits) {
        int bit = rr_bit(&r);
        if (bit != 0) {
            return -1;
        }
        r.bitpos++;
    }
    return 0;
}

int h264_validate_non_vcl(const byte * nal, size_t size) {
    byte * rbsp;
    size_t rbsp_size;
    uint32 nal_type;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0) {
        return -1;
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }

    nal_type = h264_nal_type(nal, size);
    switch (nal_type) {
        case H264_NAL_AUD:
            result = validate_aud(rbsp, rbsp_size);
            break;
        case H264_NAL_FILLER:
            result = validate_filler(rbsp, rbsp_size);
            break;
        case H264_NAL_SEI:
            result = validate_sei(rbsp, rbsp_size);
            break;
        default:
            result = -1;
    }

    free(rbsp);
    return result;
}

/* ------------------------------------------------------------------ */
/* PPS and slice header identifier parsing                            */
/* ------------------------------------------------------------------ */

int h264_parse_pps_ids(const byte * nal, size_t size,
                       uint32 * pps_id, uint32 * pps_sps_id) {
    byte * rbsp;
    size_t rbsp_size;
    rbsp_reader r;
    uint32 value, id, sps_id;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0
        || h264_nal_type(nal, size) != H264_NAL_PPS) {
        return -1;
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }

    result = -1;
    rr_init(&r, rbsp, rbsp_size);
    if (rr_bits(&r, 8, &value) != 0
        || rr_ue(&r, &id) != 0 || id > H264_MAX_PPS_ID
        || rr_ue(&r, &sps_id) != 0 || sps_id > H264_MAX_SPS_ID) {
        goto done;
    }
    *pps_id = id;
    *pps_sps_id = sps_id;
    result = 0;

done:
    free(rbsp);
    return result;
}

int h264_parse_slice_pps_id(const byte * nal, size_t size, uint32 * pps_id) {
    byte * rbsp;
    size_t rbsp_size;
    rbsp_reader r;
    uint32 value, id;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0) {
        return -1;
    }
    {
        uint32 nal_type = h264_nal_type(nal, size);
        if (nal_type != H264_NAL_CODED_SLICE
            && nal_type != H264_NAL_CODED_SLICE_IDR) {
            return -1;
        }
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }

    result = -1;
    rr_init(&r, rbsp, rbsp_size);
    /* nal header, first_mb_in_slice, slice_type, pic_parameter_set_id */
    if (rr_bits(&r, 8, &value) != 0
        || rr_ue(&r, &value) != 0
        || rr_ue(&r, &value) != 0
        || rr_ue(&r, &id) != 0 || id > H264_MAX_PPS_ID) {
        goto done;
    }
    *pps_id = id;
    result = 0;

done:
    free(rbsp);
    return result;
}

/* ------------------------------------------------------------------ */
/* Identifier rewriting                                               */
/* ------------------------------------------------------------------ */

/*
    Generic Exp-Golomb identifier rewriter. It re-emits the fixed NAL header,
    re-emits `keep_codes` leading ue(v) codes verbatim, replaces the next
    `replace_count` ue(v) codes with the given new values, then preserves
    every remaining payload bit before writing fresh rbsp_trailing_bits.
*/
static int rewrite_ue_codes(const byte * nal, size_t size,
                            uint32 fixed_bits,
                            uint32 keep_codes,
                            const uint32 * new_values, uint32 replace_count,
                            byte * out, size_t out_cap, size_t * out_size) {
    byte * rbsp;
    byte * new_rbsp;
    byte * ebsp;
    size_t rbsp_size, payload_bits, new_rbsp_cap, ebsp_cap, ebsp_size;
    size_t i, bit;
    rbsp_reader r;
    rbsp_writer w;
    uint32 value, header;
    int result;

    if (size < 2 || h264_nal_forbidden_zero_bit(nal, size) != 0) {
        return -1;
    }
    rbsp = rbsp_dup(nal, size, &rbsp_size);
    if (rbsp == NULL) {
        return -1;
    }
    if (rbsp_payload_bit_length(rbsp, rbsp_size, &payload_bits) != 0) {
        free(rbsp);
        return -1;
    }

    /* identifiers only grow the RBSP by a few bytes; leave generous room */
    new_rbsp_cap = rbsp_size + 64;
    ebsp_cap = new_rbsp_cap + new_rbsp_cap / 2 + 1;
    new_rbsp = (byte *) malloc(new_rbsp_cap);
    ebsp = (byte *) malloc(ebsp_cap);
    if (new_rbsp == NULL || ebsp == NULL) {
        free(rbsp);
        free(new_rbsp);
        free(ebsp);
        return -1;
    }

    result = -1;
    rr_init(&r, rbsp, rbsp_size);
    rw_init(&w, new_rbsp, new_rbsp_cap);

    if (fixed_bits < 8 || rr_bits(&r, 8, &header) != 0
        || rw_bits(&w, header, 8) != 0) {
        goto done;
    }
    /* fixed non-Exp-Golomb prefix following the NAL header byte */
    for (bit = 8; bit < fixed_bits; bit++) {
        int b = (rbsp[bit >> 3] >> (7 - (bit & 7))) & 1;
        r.bitpos++;
        if (rw_bit(&w, b) != 0) {
            goto done;
        }
    }
    for (i = 0; i < keep_codes; i++) {
        if (rr_ue(&r, &value) != 0 || rw_ue(&w, value) != 0) {
            goto done;
        }
    }
    for (i = 0; i < replace_count; i++) {
        if (rr_ue(&r, &value) != 0 || rw_ue(&w, new_values[i]) != 0) {
            goto done;
        }
    }
    /* preserve the rest of the RBSP payload bit for bit */
    for (bit = r.bitpos; bit < payload_bits; bit++) {
        int b = (rbsp[bit >> 3] >> (7 - (bit & 7))) & 1;
        if (rw_bit(&w, b) != 0) {
            goto done;
        }
    }
    if (rw_trailing(&w) != 0) {
        goto done;
    }

    if (h264_rbsp_to_ebsp(new_rbsp, w.bitpos / 8, ebsp, ebsp_cap,
                          &ebsp_size) != 0) {
        goto done;
    }
    if (ebsp_size > out_cap) {
        goto done;
    }
    memcpy(out, ebsp, ebsp_size);
    *out_size = ebsp_size;
    result = 0;

done:
    free(rbsp);
    free(new_rbsp);
    free(ebsp);
    return result;
}

int h264_rewrite_sps_id(const byte * nal, size_t size, uint32 new_sps_id,
                        byte * out, size_t out_cap, size_t * out_size) {
    if (h264_nal_type(nal, size) != H264_NAL_SPS
        || new_sps_id > H264_MAX_SPS_ID) {
        return -1;
    }
    /* SPS layout: NAL header + profile/compatibility/level (24 fixed bits),
       then seq_parameter_set_id as the first ue(v) code */
    return rewrite_ue_codes(nal, size, 32, 0, &new_sps_id, 1,
                            out, out_cap, out_size);
}

int h264_rewrite_pps_ids(const byte * nal, size_t size,
                         uint32 new_pps_id, uint32 new_sps_id,
                         byte * out, size_t out_cap, size_t * out_size) {
    uint32 values[2];

    if (h264_nal_type(nal, size) != H264_NAL_PPS
        || new_pps_id > H264_MAX_PPS_ID
        || new_sps_id > H264_MAX_SPS_ID) {
        return -1;
    }
    /* PPS layout: pic_parameter_set_id as ue #1, seq_parameter_set_id #2 */
    values[0] = new_pps_id;
    values[1] = new_sps_id;
    return rewrite_ue_codes(nal, size, 8, 0, values, 2, out, out_cap, out_size);
}

int h264_rewrite_slice_pps_id(const byte * nal, size_t size,
                              uint32 new_pps_id,
                              byte * out, size_t out_cap, size_t * out_size) {
    uint32 nal_type;

    nal_type = h264_nal_type(nal, size);
    if ((nal_type != H264_NAL_CODED_SLICE
         && nal_type != H264_NAL_CODED_SLICE_IDR)
        || new_pps_id > H264_MAX_PPS_ID) {
        return -1;
    }
    /* slice header: first_mb_in_slice ue #1, slice_type ue #2, pps_id #3 */
    return rewrite_ue_codes(nal, size, 8, 2, &new_pps_id, 1,
                            out, out_cap, out_size);
}
