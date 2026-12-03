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
#include "avc_rewrite.h"

#include <string.h>

void avc_bit_writer_init(avc_bit_writer * w, byte * data, size_t capacity_bytes) {
    w->data = data;
    w->capacity = capacity_bytes;
    w->bit_position = 0;
    if (data != NULL && capacity_bytes > 0) {
        memset(data, 0, capacity_bytes);
    }
}

int avc_bit_writer_ok(const avc_bit_writer * w) {
    return w->bit_position <= w->capacity * 8;
}

void avc_bit_writer_put_bit(avc_bit_writer * w, uint8 bit) {
    if (w->bit_position >= w->capacity * 8) {
        /* mark overflow: position keeps growing so callers can detect it */
        w->bit_position++;
        return;
    }
    if (bit) {
        w->data[w->bit_position >> 3] |= (byte)(0x80 >> (w->bit_position & 7));
    }
    w->bit_position++;
}

void avc_bit_writer_put_bits(avc_bit_writer * w, uint32 value, uint32 count) {
    uint32 i;

    for (i = 0; i < count; i++) {
        avc_bit_writer_put_bit(w, (uint8)((value >> (count - 1 - i)) & 1));
    }
}

void avc_bit_writer_put_ue(avc_bit_writer * w, uint32 value) {
    uint32 significant_bits, i;
    uint32 v;

    significant_bits = 0;
    v = value + 1;
    while ((v >> (significant_bits + 1)) != 0) {
        significant_bits++;
    }

    /* leading zeros */
    for (i = 0; i < significant_bits; i++) {
        avc_bit_writer_put_bit(w, 0);
    }
    /* the 1 bit and the value */
    avc_bit_writer_put_bits(w, v, significant_bits + 1);
}

void avc_bit_writer_put_se(avc_bit_writer * w, sint32 value) {
    uint32 code;

    if (value <= 0) {
        code = (uint32)(-2 * (sint64)value);
    }
    else {
        code = (uint32)(2 * (sint64)value - 1);
    }
    avc_bit_writer_put_ue(w, code);
}

size_t avc_bit_writer_bytes(const avc_bit_writer * w) {
    return (w->bit_position + 7) / 8;
}

void avc_bit_reader_init(avc_bit_reader * r, const byte * data, size_t size) {
    r->data = data;
    r->size = size;
    r->bit_position = 0;
}

size_t avc_bit_reader_position(const avc_bit_reader * r) {
    return r->bit_position;
}

size_t avc_bit_reader_bits_left(const avc_bit_reader * r) {
    return r->size * 8 - r->bit_position;
}

int avc_bit_reader_get_bit(avc_bit_reader * r, uint8 * bit) {
    if (r->bit_position >= r->size * 8) {
        return 0;
    }
    *bit = (uint8)((r->data[r->bit_position >> 3] >> (7 - (r->bit_position & 7))) & 1);
    r->bit_position++;
    return 1;
}

int avc_bit_reader_get_bits(avc_bit_reader * r, uint32 count, uint32 * value) {
    uint32 i;
    uint32 result;
    uint8 bit;

    if (count > 32 || r->bit_position + count > r->size * 8) {
        return 0;
    }

    result = 0;
    for (i = 0; i < count; i++) {
        if (!avc_bit_reader_get_bit(r, &bit)) {
            return 0;
        }
        result = (result << 1) | bit;
    }
    *value = result;
    return 1;
}

int avc_bit_reader_get_ue(avc_bit_reader * r, uint32 * value) {
    uint32 leading_zeros, suffix;

    leading_zeros = 0;
    for (;;) {
        uint8 bit;
        if (!avc_bit_reader_get_bit(r, &bit)) {
            return 0;
        }
        if (bit) {
            break;
        }
        leading_zeros++;
        if (leading_zeros >= 32) {
            return 0;
        }
    }

    if (leading_zeros == 0) {
        *value = 0;
        return 1;
    }

    if (!avc_bit_reader_get_bits(r, leading_zeros, &suffix)) {
        return 0;
    }

    if (leading_zeros == 32) {
        if (suffix != 0) {
            return 0;
        }
        *value = 0xFFFFFFFFUL;
        return 1;
    }
    *value = ((uint32)1 << leading_zeros) - 1 + suffix;
    return 1;
}

int avc_bit_reader_get_se(avc_bit_reader * r, sint32 * value) {
    uint32 code;

    if (!avc_bit_reader_get_ue(r, &code)) {
        return 0;
    }
    if (code == 0) {
        *value = 0;
    }
    else if ((code & 1) == 0) {
        *value = -(sint32)(code >> 1);
    }
    else {
        *value = (sint32)((code >> 1) + 1);
    }
    return 1;
}

int avc_bit_reader_skip(avc_bit_reader * r, size_t count) {
    if (r->bit_position + count > r->size * 8) {
        return 0;
    }
    r->bit_position += count;
    return 1;
}

int avc_rbsp_from_nal(const byte * nal, size_t nal_size, byte * rbsp, size_t rbsp_capacity, size_t * rbsp_size) {
    size_t i, out;

    if (nal_size < 1 || rbsp_capacity < 1) {
        return 0;
    }

    /* keep the NAL unit header byte as is */
    rbsp[0] = nal[0];
    out = 1;
    for (i = 1; i < nal_size; i++) {
        /* an emulation prevention byte may only follow two zero bytes */
        if (i + 2 < nal_size
        && nal[i] == 0x00
        && nal[i + 1] == 0x00
        && nal[i + 2] == 0x03) {
            if (out >= rbsp_capacity) {
                return 0;
            }
            rbsp[out++] = 0x00;
            rbsp[out++] = 0x00;
            i += 2;
        }
        else {
            if (out >= rbsp_capacity) {
                return 0;
            }
            rbsp[out++] = nal[i];
        }
    }

    *rbsp_size = out;
    return 1;
}

int avc_nal_from_rbsp(const byte * rbsp, size_t rbsp_size, byte * nal, size_t nal_capacity, size_t * nal_size) {
    size_t i, out;
    uint32 zeros;

    if (rbsp_size < 1 || nal_capacity < 1) {
        return 0;
    }

    /* keep the NAL unit header byte as is */
    nal[0] = rbsp[0];
    out = 1;
    zeros = (nal[0] == 0x00) ? 1 : 0;
    for (i = 1; i < rbsp_size; i++) {
        byte b = rbsp[i];
        if (zeros >= 2 && b <= 0x03) {
            if (out >= nal_capacity) {
                return 0;
            }
            nal[out++] = 0x03;
            zeros = 0;
        }
        if (out >= nal_capacity) {
            return 0;
        }
        nal[out++] = b;
        if (b == 0x00) {
            zeros++;
        }
        else {
            zeros = 0;
        }
    }

    *nal_size = out;
    return 1;
}

int avc_nal_header(const byte * nal, size_t nal_size, uint8 * nal_ref_idc, uint8 * nal_unit_type) {
    if (nal_size < 1) {
        return 0;
    }
    if ((nal[0] & 0x80) != 0) {
        return 0;
    }
    if (nal_ref_idc != NULL) {
        *nal_ref_idc = (uint8)((nal[0] >> 5) & 3);
    }
    if (nal_unit_type != NULL) {
        *nal_unit_type = (uint8)(nal[0] & 0x1F);
    }
    return 1;
}
