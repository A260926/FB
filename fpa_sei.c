/*
 * fpa_sei.c - Typed Frame Packing Arrangement SEI (ITU-T H.264 08/2024 D.1.26)
 *
 * See fpa_sei.h for the scope and integration model.  The bit-level
 * read/write helpers come from the library's bs.h, exactly like the
 * built-in SEI parsers.
 *
 * This library is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation; either version 2.1 of the
 * License, or (at your option) any later version.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bs.h"
#include "h264_stream.h"
#include "h264_sei.h"
#include "fpa_sei.h"

/* ------------------------------------------------------------------ */
/* D.1.26 frame_packing_arrangement() syntax                           */
/* ------------------------------------------------------------------ */

int fpa_message_decode(const uint8_t* payload, size_t payload_len,
                       fpa_message_t* out)
{
    bs_t b;

    if (payload == NULL || out == NULL || payload_len == 0)
    {
        return FPA_ERR_ARG;
    }

    memset(out, 0, sizeof(*out));
    bs_init(&b, (uint8_t*)payload, payload_len);

    out->arrangement_id          = bs_read_ue(&b);
    out->cancel_flag             = (int)bs_read_u1(&b);

    if (!out->cancel_flag)
    {
        out->arrangement_type             = (uint8_t)bs_read_u(&b, 7);
        out->quincunx_sampling_flag       = (int)bs_read_u1(&b);
        out->content_interpretation_type  = (uint8_t)bs_read_u(&b, 6);

        out->spatial_flipping_flag        = (int)bs_read_u1(&b);
        out->frame0_flipped_flag          = (int)bs_read_u1(&b);
        out->field_views_flag             = (int)bs_read_u1(&b);
        out->current_frame_is_frame0_flag = (int)bs_read_u1(&b);
        out->frame0_self_contained_flag   = (int)bs_read_u1(&b);
        out->frame1_self_contained_flag   = (int)bs_read_u1(&b);

        /*
         * D.1.26: the four grid positions are present only when
         * quincunx_sampling_flag == 0 and arrangement_type != 5
         * (frame alternation has no sampling grid).
         */
        if (!out->quincunx_sampling_flag && out->arrangement_type != 5)
        {
            out->grid_present                 = 1;
            out->frame0_grid_position_x       = (uint8_t)bs_read_u(&b, 4);
            out->frame0_grid_position_y       = (uint8_t)bs_read_u(&b, 4);
            out->frame1_grid_position_x       = (uint8_t)bs_read_u(&b, 4);
            out->frame1_grid_position_y       = (uint8_t)bs_read_u(&b, 4);
        }

        out->reserved_byte        = (uint8_t)bs_read_u8(&b);
        out->repetition_period    = bs_read_ue(&b);
    }

    out->extension_flag = (int)bs_read_u1(&b);

    if (bs_overrun(&b))
    {
        return FPA_ERR_TRUNCATED;
    }

    return FPA_OK;
}

int fpa_message_encode_buf(const fpa_message_t* m, uint8_t* buf, size_t cap,
                           size_t* out_len)
{
    bs_t b;
    size_t used;

    if (m == NULL || buf == NULL)
    {
        return FPA_ERR_ARG;
    }
    if (cap < 8)
    {
        return FPA_ERR_TRUNCATED;
    }

    /* Deterministic padding of the unused tail bits. */
    memset(buf, 0, cap);
    bs_init(&b, buf, cap);

    bs_write_ue(&b, m->arrangement_id);
    bs_write_u1(&b, m->cancel_flag ? 1u : 0u);

    if (!m->cancel_flag)
    {
        bs_write_u(&b, 7,  m->arrangement_type & 0x7Fu);
        bs_write_u1(&b, m->quincunx_sampling_flag ? 1u : 0u);
        bs_write_u(&b, 6,  m->content_interpretation_type & 0x3Fu);

        bs_write_u1(&b, m->spatial_flipping_flag ? 1u : 0u);
        bs_write_u1(&b, m->frame0_flipped_flag ? 1u : 0u);
        bs_write_u1(&b, m->field_views_flag ? 1u : 0u);
        bs_write_u1(&b, m->current_frame_is_frame0_flag ? 1u : 0u);
        bs_write_u1(&b, m->frame0_self_contained_flag ? 1u : 0u);
        bs_write_u1(&b, m->frame1_self_contained_flag ? 1u : 0u);

        if (!m->quincunx_sampling_flag && m->arrangement_type != 5)
        {
            bs_write_u(&b, 4, m->frame0_grid_position_x & 0x0Fu);
            bs_write_u(&b, 4, m->frame0_grid_position_y & 0x0Fu);
            bs_write_u(&b, 4, m->frame1_grid_position_x & 0x0Fu);
            bs_write_u(&b, 4, m->frame1_grid_position_y & 0x0Fu);
        }

        bs_write_u8(&b, m->reserved_byte);
        bs_write_ue(&b, m->repetition_period);
    }

    bs_write_u1(&b, m->extension_flag ? 1u : 0u);

    /*
     * Byte-align the payload itself with rbsp_stop_one_bit followed by
     * rbsp_alignment_zero_bit.  Real encoders (verified against x264's
     * --frame-packing output) pack the FPA syntax this way; the SEI RBSP
     * trailing bits are emitted separately by write_nal_unit() after all
     * SEI messages.
     */
    bs_write_u1(&b, 1u);
    while (!bs_byte_aligned(&b))
    {
        bs_write_u1(&b, 0u);
    }

    if (bs_overrun(&b))
    {
        return FPA_ERR_TRUNCATED;
    }

    used = (size_t)bs_pos(&b);
    if (out_len != NULL)
    {
        *out_len = used;
    }
    return FPA_OK;
}

int fpa_message_encode(const fpa_message_t* m, uint8_t** out, size_t* out_len)
{
    /* The full syntax with 32-bit ue values is far below 64 bytes. */
    enum { FPA_ENCODE_CAP = 64 };
    uint8_t* buf;
    size_t len = 0;
    int rc;

    if (out == NULL)
    {
        return FPA_ERR_ARG;
    }

    buf = (uint8_t*)calloc(1, FPA_ENCODE_CAP);
    if (buf == NULL)
    {
        return FPA_ERR_NOMEM;
    }

    rc = fpa_message_encode_buf(m, buf, FPA_ENCODE_CAP, &len);
    if (rc != FPA_OK)
    {
        free(buf);
        return rc;
    }

    *out = buf;
    if (out_len != NULL)
    {
        *out_len = len;
    }
    return FPA_OK;
}

/* ------------------------------------------------------------------ */
/* h264bitstream sei_t integration                                     */
/* ------------------------------------------------------------------ */

int fpa_sei_is_fpa(const sei_t* s)
{
    return (s != NULL && s->payloadType == FPA_SEI_PAYLOAD_TYPE);
}

int fpa_sei_decode(const sei_t* s, fpa_message_t* out)
{
    if (!fpa_sei_is_fpa(s) || out == NULL)
    {
        return FPA_ERR_ARG;
    }
    return fpa_message_decode(s->data, (size_t)s->payloadSize, out);
}

int fpa_sei_append(h264_stream_t* h, const fpa_message_t* m)
{
    sei_t* s;
    uint8_t* payload = NULL;
    size_t payload_len = 0;
    int rc;

    if (h == NULL || m == NULL)
    {
        return FPA_ERR_ARG;
    }

    rc = fpa_message_encode(m, &payload, &payload_len);
    if (rc != FPA_OK)
    {
        return rc;
    }

    s = sei_new();
    if (s == NULL)
    {
        free(payload);
        return FPA_ERR_NOMEM;
    }

    s->payloadType = FPA_SEI_PAYLOAD_TYPE;
    s->payloadSize = (int)payload_len;
    s->data        = payload;

    h->num_seis++;
    h->seis = (sei_t**)realloc(h->seis, (size_t)h->num_seis * sizeof(sei_t*));
    if (h->seis == NULL)
    {
        /* sei_free() releases s->data as well (default case in sei_free). */
        sei_free(s);
        return FPA_ERR_NOMEM;
    }
    h->seis[h->num_seis - 1] = s;
    h->sei = s;

    if (h->nal != NULL)
    {
        h->nal->nal_unit_type = NAL_UNIT_TYPE_SEI;
    }

    return FPA_OK;
}

/* ------------------------------------------------------------------ */
/* Classification                                                      */
/* ------------------------------------------------------------------ */

fpa_layout_class_t fpa_classify_type(uint8_t arrangement_type)
{
    switch (arrangement_type)
    {
        case 3:  return FPA_LAYOUT_SBS;
        case 4:  return FPA_LAYOUT_TAB;
        case 0:  return FPA_LAYOUT_CHECKERBOARD;
        case 1:  return FPA_LAYOUT_COLUMN_INTERLEAVE;
        case 2:  return FPA_LAYOUT_ROW_INTERLEAVE;
        case 5:  return FPA_LAYOUT_FRAME_ALTERNATION;
        default: return FPA_LAYOUT_OTHER;
    }
}

int fpa_left_view_is_frame0(uint8_t content_interpretation_type)
{
    if (content_interpretation_type == 1) return 1;  /* frame0 = left  */
    if (content_interpretation_type == 2) return 0;  /* frame0 = right */
    return -1;                                      /* unspecified    */
}

const char* fpa_arrangement_type_name(uint8_t arrangement_type)
{
    switch (arrangement_type)
    {
        case 0:  return "checkerboard";
        case 1:  return "column-interleaved";
        case 2:  return "row-interleaved";
        case 3:  return "side-by-side";
        case 4:  return "top-bottom";
        case 5:  return "frame-alternation";
        default: return "reserved/other";
    }
}

int fpa_message_equal(const fpa_message_t* a, const fpa_message_t* b)
{
    if (a == NULL || b == NULL) return 0;
    return a->arrangement_id            == b->arrangement_id     &&
           a->cancel_flag               == b->cancel_flag        &&
           a->arrangement_type          == b->arrangement_type   &&
           a->quincunx_sampling_flag    == b->quincunx_sampling_flag &&
           a->content_interpretation_type == b->content_interpretation_type &&
           a->spatial_flipping_flag     == b->spatial_flipping_flag &&
           a->frame0_flipped_flag       == b->frame0_flipped_flag &&
           a->field_views_flag          == b->field_views_flag    &&
           a->current_frame_is_frame0_flag == b->current_frame_is_frame0_flag &&
           a->frame0_self_contained_flag == b->frame0_self_contained_flag &&
           a->frame1_self_contained_flag == b->frame1_self_contained_flag &&
           a->grid_present              == b->grid_present       &&
           a->frame0_grid_position_x    == b->frame0_grid_position_x &&
           a->frame0_grid_position_y    == b->frame0_grid_position_y &&
           a->frame1_grid_position_x    == b->frame1_grid_position_x &&
           a->frame1_grid_position_y    == b->frame1_grid_position_y &&
           a->reserved_byte             == b->reserved_byte      &&
           a->repetition_period         == b->repetition_period   &&
           a->extension_flag            == b->extension_flag;
}
