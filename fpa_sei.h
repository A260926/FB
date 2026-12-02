/*
 * fpa_sei.h - Typed Frame Packing Arrangement SEI (payloadType 45)
 *
 * Implements the Frame Packing Arrangement syntax of ITU-T H.264
 * (08/2024) Annex D, clause D.1.26 (the syntax is unchanged from the
 * earlier editions, D.1.25 in H.264 (02/2016) and friends).
 *
 * h264bitstream treats SEI messages it does not model as raw payload
 * bytes in sei_t::data / sei_t::payloadSize (see read_sei_payload() in
 * h264_sei.c).  This module layers the typed D.1.26 representation on top
 * of that raw access:
 *
 *   - fpa_message_decode() turns the exact payload bytes of a type-45
 *     SEI message (the bytes stored in sei_t::data) into fpa_message_t;
 *   - fpa_message_encode[_buf]() serializes a fpa_message_t back to the
 *     same byte vector convention;
 *   - fpa_sei_decode() / fpa_sei_append() connect the typed model to an
 *     h264_stream_t's sei_t list without touching any other SEI message,
 *     so adjacent unknown/raw messages keep their original bytes.
 *
 * The encoded payload is byte-aligned with the RBSP stop bit followed by
 * alignment zero bits (the same convention produced by x264's
 * --frame-packing writer and accepted by every H.264 decoder).  The
 * outer SEI RBSP trailing bits are added later by write_nal_unit().
 *
 * This library is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation; either version 2.1 of the
 * License, or (at your option) any later version.
 */

#ifndef _FPA_SEI_H
#define _FPA_SEI_H

#include <stdint.h>
#include <stddef.h>

#include "h264_stream.h"   /* h264_stream_t (pulls in h264_sei.h / sei_t) */

#ifdef __cplusplus
extern "C" {
#endif

/* D.1.26: frame_packing_arrangement SEI message payload type. */
#define FPA_SEI_PAYLOAD_TYPE 45

/* Return codes shared by the FPA codec and the presentation resolver. */
typedef enum
{
    FPA_OK                       = 0,
    FPA_ERR_ARG                  = -1, /* bad pointer / argument            */
    FPA_ERR_TRUNCATED            = -2, /* payload shorter than the syntax   */
    FPA_ERR_NOMEM                = -3,
    FPA_ERR_UNSUPPORTED_PERIOD   = -4, /* repetition_period not 0 or 1      */
    FPA_ERR_NOT_DELIVERED        = -5, /* POC not presented yet / not cached */
    FPA_ERR_OUT_OF_ORDER         = -6  /* presentation POC went backwards    */
} fpa_rc_t;

/*
 * Classified packing layout.  The numeric values match
 * frame_packing_arrangement_type in Table D.?? of the standard; only the
 * two layouts this task targets (3 side-by-side, 4 top-bottom) and a
 * generic "other" bucket are classified.
 */
typedef enum
{
    FPA_LAYOUT_UNKNOWN = 0,
    FPA_LAYOUT_CHECKERBOARD      = 0, /* type 0 */
    FPA_LAYOUT_COLUMN_INTERLEAVE = 1, /* type 1 */
    FPA_LAYOUT_ROW_INTERLEAVE    = 2, /* type 2 */
    FPA_LAYOUT_SBS               = 3, /* type 3: side-by-side              */
    FPA_LAYOUT_TAB               = 4, /* type 4: top-bottom                */
    FPA_LAYOUT_FRAME_ALTERNATION = 5, /* type 5 */
    FPA_LAYOUT_OTHER             = 127
} fpa_layout_class_t;

/*
 * Typed representation of one frame_packing_arrangement() message.
 *
 * Every D.1.26 syntax element is stored.  The four sampling-grid fields
 * are only present on the wire when
 *     quincunx_sampling_flag == 0 && arrangement_type != 5
 * in which case grid_present is set to 1 and the grid fields are valid;
 * otherwise grid_present is 0 and the grid fields are zero.
 */
typedef struct
{
    uint32_t arrangement_id;                 /* ue(v)  */

    int      cancel_flag;                    /* u(1): frame_packing_arrangement_cancel_flag */

    /* Valid only when cancel_flag == 0. */
    uint8_t  arrangement_type;               /* u(7): 3 = SBS, 4 = TAB, ... */
    int      quincunx_sampling_flag;         /* u(1) */
    uint8_t  content_interpretation_type;    /* u(6): 0 unspecified,
                                                1 frame0 = left view,
                                                2 frame0 = right view */
    int      spatial_flipping_flag;          /* u(1) */
    int      frame0_flipped_flag;            /* u(1) */
    int      field_views_flag;               /* u(1) */
    int      current_frame_is_frame0_flag;   /* u(1) */
    int      frame0_self_contained_flag;     /* u(1) */
    int      frame1_self_contained_flag;     /* u(1) */

    int      grid_present;                   /* parsed presence condition */
    uint8_t  frame0_grid_position_x;         /* u(4), conditional */
    uint8_t  frame0_grid_position_y;         /* u(4), conditional */
    uint8_t  frame1_grid_position_x;         /* u(4), conditional */
    uint8_t  frame1_grid_position_y;         /* u(4), conditional */

    uint8_t  reserved_byte;                  /* u(8), frame_packing_arrangement_reserved_byte */
    uint32_t repetition_period;              /* ue(v): 0 = current picture only,
                                                1 = persists across frames;
                                                other values are not supported
                                                by the resolver */

    int      extension_flag;                 /* u(1) */
} fpa_message_t;

/* Decode the FPA payload bytes of one SEI message (sei_t::data with
 * sei_t::payloadSize bytes, i.e. the RBSP payload after emulation-prevention
 * removal).  Returns FPA_OK or a negative fpa_rc_t. */
int fpa_message_decode(const uint8_t* payload, size_t payload_len,
                       fpa_message_t* out);

/* Encode into a caller-provided buffer.  On success *out_len is the number
 * of payload bytes written (including byte-alignment padding).  Returns
 * FPA_ERR_TRUNCATED if cap is too small. */
int fpa_message_encode_buf(const fpa_message_t* m, uint8_t* buf, size_t cap,
                           size_t* out_len);

/* Encode into a freshly malloc'd byte vector (*out is owned by the caller
 * and must be freed with free()). */
int fpa_message_encode(const fpa_message_t* m, uint8_t** out, size_t* out_len);

/* True when s is a Frame Packing Arrangement SEI message. */
int fpa_sei_is_fpa(const sei_t* s);

/* Decode the typed message directly from an h264bitstream sei_t. */
int fpa_sei_decode(const sei_t* s, fpa_message_t* out);

/* Append a typed FPA message as a new sei_t (payloadType 45) to the SEI
 * list of h.  Existing messages (including raw/unknown ones) are left
 * untouched.  The new sei_t owns the encoded payload buffer and is freed
 * together with h by h264_free().  The NAL header type is set to
 * NAL_UNIT_TYPE_SEI (nal_ref_idc is left for the caller). */
int fpa_sei_append(h264_stream_t* h, const fpa_message_t* m);

/* Classification / interpretation helpers. */
fpa_layout_class_t fpa_classify_type(uint8_t arrangement_type);

/* Returns 1 when content_interpretation_type == 1 (frame0 is the left
 * view), 0 when == 2 (frame0 is the right view), -1 when unspecified. */
int fpa_left_view_is_frame0(uint8_t content_interpretation_type);

/* Short human-readable name for an arrangement type ("side-by-side",
 * "top-bottom", ...).  Never returns NULL. */
const char* fpa_arrangement_type_name(uint8_t arrangement_type);

/* Field-wise equality of two typed messages (used by tests). */
int fpa_message_equal(const fpa_message_t* a, const fpa_message_t* b);

#ifdef __cplusplus
}
#endif

#endif /* _FPA_SEI_H */
