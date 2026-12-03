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
#ifndef __AVC_REWRITE_H__
#define __AVC_REWRITE_H__

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* minimum size of the RBSP scratch buffers, in bytes */
#define AVC_REWRITE_SPS_MAX 4096
#define AVC_REWRITE_PPS_MAX 1024
#define AVC_REWRITE_NAL_MAX  (1024 * 1024)

/* a growable bit writer working on a raw RBSP byte buffer */
typedef struct __avc_bit_writer {
    byte * data;
    size_t capacity;
    size_t bit_position;
} avc_bit_writer;

void avc_bit_writer_init(avc_bit_writer * w, byte * data, size_t capacity_bytes);
void avc_bit_writer_put_bit(avc_bit_writer * w, uint8 bit);
void avc_bit_writer_put_bits(avc_bit_writer * w, uint32 value, uint32 count);
void avc_bit_writer_put_ue(avc_bit_writer * w, uint32 value);
void avc_bit_writer_put_se(avc_bit_writer * w, sint32 value);
size_t avc_bit_writer_bytes(const avc_bit_writer * w);
/* true when the writer still fits in its buffer */
int avc_bit_writer_ok(const avc_bit_writer * w);

/* same interface as bitstream.h but bounds checked */
typedef struct __avc_bit_reader {
    const byte * data;
    size_t size;
    size_t bit_position;
} avc_bit_reader;

void avc_bit_reader_init(avc_bit_reader * r, const byte * data, size_t size);
int avc_bit_reader_get_bit(avc_bit_reader * r, uint8 * bit);
int avc_bit_reader_get_bits(avc_bit_reader * r, uint32 count, uint32 * value);
int avc_bit_reader_get_ue(avc_bit_reader * r, uint32 * value);
int avc_bit_reader_get_se(avc_bit_reader * r, sint32 * value);
int avc_bit_reader_skip(avc_bit_reader * r, size_t count);
size_t avc_bit_reader_position(const avc_bit_reader * r);
size_t avc_bit_reader_bits_left(const avc_bit_reader * r);

/* remove emulation prevention bytes, keeping the NAL unit header byte */
int avc_rbsp_from_nal(const byte * nal, size_t nal_size, byte * rbsp, size_t rbsp_capacity, size_t * rbsp_size);
/* insert emulation prevention bytes, keeping the NAL unit header byte */
int avc_nal_from_rbsp(const byte * rbsp, size_t rbsp_size, byte * nal, size_t nal_capacity, size_t * nal_size);
/* parse the header of a NAL unit: forbidden bit, nal_ref_idc and nal_unit_type */
int avc_nal_header(const byte * nal, size_t nal_size, uint8 * nal_ref_idc, uint8 * nal_unit_type);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __AVC_REWRITE_H__ */
