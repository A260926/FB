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
#ifndef __H264_H__
#define __H264_H__

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* H.264 NAL unit types */
#define H264_NAL_CODED_SLICE            1
#define H264_NAL_CODED_SLICE_IDR        5
#define H264_NAL_SEI                    6
#define H264_NAL_SPS                    7
#define H264_NAL_PPS                    8
#define H264_NAL_AUD                    9
#define H264_NAL_FILLER                 12

/* SEI payload types */
#define H264_SEI_USER_DATA_UNREGISTERED 5

/* parameter set identifier limits */
#define H264_MAX_SPS_ID 31
#define H264_MAX_PPS_ID 255

typedef struct __h264_sps_info {
    uint32 profile_idc;
    uint32 constraint_flags;
    uint32 level_idc;
    uint32 sps_id;
    uint32 log2_max_frame_num_minus4;
    uint32 pic_order_cnt_type;
    uint32 log2_max_pic_order_cnt_lsb_minus4;
    uint32 frame_mbs_only_flag;
    uint32 width_in_mbs;
    uint32 height_in_map_units;
    uint32 visible_width;
    uint32 visible_height;
} h264_sps_info;

/* NAL unit header accessors, the NAL includes its header byte */
uint32 h264_nal_forbidden_zero_bit(const byte * nal, size_t size);
uint32 h264_nal_ref_idc(const byte * nal, size_t size);
uint32 h264_nal_type(const byte * nal, size_t size);

/*
    Convert between EBSP (as stored inside FLV, with emulation prevention
    bytes) and RBSP. Return 0 on success, -1 on a malformed escape sequence
    or an output buffer overflow.
*/
int h264_ebsp_to_rbsp(const byte * ebsp, size_t ebsp_size,
                      byte * rbsp, size_t rbsp_cap, size_t * rbsp_size);
int h264_rbsp_to_ebsp(const byte * rbsp, size_t rbsp_size,
                      byte * ebsp, size_t ebsp_cap, size_t * ebsp_size);

/* An RBSP stream must end with a stop bit followed by alignment zeroes. */
int h264_rbsp_check_trailing_bits(const byte * rbsp, size_t rbsp_size);

/* Parse a SPS NAL unit (EBSP). Returns 0 on success, -1 on any error. */
int h264_parse_sps(const byte * nal, size_t size, h264_sps_info * info);

/*
    Read the pic_parameter_set_id and its referenced seq_parameter_set_id
    from a PPS NAL unit (EBSP). Returns 0 on success, -1 on any error.
*/
int h264_parse_pps_ids(const byte * nal, size_t size,
                       uint32 * pps_id, uint32 * pps_sps_id);

/*
    Read the pic_parameter_set_id referenced by a slice NAL unit (EBSP).
    Returns 0 on success, -1 on any error.
*/
int h264_parse_slice_pps_id(const byte * nal, size_t size, uint32 * pps_id);

/*
    Read no_output_of_prior_pics_flag from an IDR slice NAL unit (EBSP),
    using the parsed SPS it belongs to. Returns 0 or 1 on success, -1 on
    error.
*/
int h264_idr_no_output_of_prior_pics(const byte * nal, size_t size,
                                     const h264_sps_info * sps);

/*
    Validate the non-VCL NAL units we accept: access unit delimiters, filler
    data and user_data_unregistered SEI messages. Returns 0 on success, -1
    on any unsupported or malformed content.
*/
int h264_validate_non_vcl(const byte * nal, size_t size);

/*
    Rewrite parameter set or slice header identifiers. The input is an EBSP
    NAL unit; the output is a freshly escaped EBSP NAL unit. Only the target
    Exp-Golomb codes (and the alignment/escaping they imply) may change.
    Returns 0 on success, -1 on error.
*/
int h264_rewrite_sps_id(const byte * nal, size_t size, uint32 new_sps_id,
                        byte * out, size_t out_cap, size_t * out_size);
int h264_rewrite_pps_ids(const byte * nal, size_t size,
                         uint32 new_pps_id, uint32 new_sps_id,
                         byte * out, size_t out_cap, size_t * out_size);
int h264_rewrite_slice_pps_id(const byte * nal, size_t size, uint32 new_pps_id,
                              byte * out, size_t out_cap, size_t * out_size);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __H264_H__ */
