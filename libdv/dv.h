/*
 *  dv.h
 *
 *     Copyright (C) Charles 'Buck' Krasic - April 2000
 *     Copyright (C) Erik Walthinsen - April 2000
 *
 *  This file is part of libdv, a free DV (IEC 61834/SMPTE 314M)
 *  codec.
 *
 *  libdv is free software; you can redistribute it and/or modify it
 *  under the terms of the GNU Lesser Public License as published by
 *  the Free Software Foundation; either version 2.1, or (at your
 *  option) any later version.
 *   
 *  libdv is distributed in the hope that it will be useful, but
 *  WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser Public License for more details.
 *   
 *  You should have received a copy of the GNU Lesser Public License
 *  along with libdv; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA. 
 *
 *  The libdv homepage is http://libdv.sourceforge.net/.  
 */

/** @file
 *  @ingroup decoder
 *  @ingroup encoder
 *  @brief   Interface for @link decoder DV Decoder @endlink
 */

/** @addtogroup decoder DV Decoder
 *  @{
 */

#ifndef DV_H
#define DV_H


#include <libdv/dv_types.h>

#include <stdio.h>
#include <inttypes.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Main API */
extern dv_decoder_t *dv_decoder_new     (int ignored, int clamp_luma,
	                  int clamp_chroma);
extern void         dv_decoder_free     (dv_decoder_t*);
extern void         dv_init             (int clamp_luma, int clamp_chroma);
extern void         dv_cleanup          (void);
extern void         dv_reconfigure      (int clamp_luma, int clamp_chroma); 
extern int          dv_parse_header     (dv_decoder_t *dv, const uint8_t *buffer);
extern void         dv_parse_packs      (dv_decoder_t *dv, const uint8_t *buffer);
extern void         dv_decode_full_frame(dv_decoder_t *dv, 
					  const uint8_t *buffer, dv_color_space_t color_space,
					  uint8_t **pixels, int *pitches);
/* ---------------------------------------------------------------------------
 * Direct-to-two-field planar decode
 *
 * DV video is interlaced.  In the display raster, frame row y belongs to
 * field (y & 1): field 0 receives the even display rows (0,2,4,...) and
 * field 1 the odd display rows (1,3,5,...).  dv_decode_fields() delivers
 * the two fields as independent half-height planar Y/U/V views that the
 * caller can hand straight to a field-based preview / capture pipeline.
 *
 * Nothing is deinterlaced, line-doubled, frame-rate converted or time
 * reordered: every compressed segment of the DV frame is parsed and
 * VLC-decoded exactly as in dv_decode_full_frame(), even when only one
 * field view is supplied.
 *
 * Native sampling layouts covered:
 *   - 525/60 (NTSC) 4:1:1: field Y is 720 x 240; each field U/V plane is
 *     180 x 240 (chroma keeps the full vertical rate of the frame and is
 *     split by display-row parity together with luma).  The special
 *     right-edge macroblock placement (mb->x >= 704, the 16x16 "right
 *     edge are 420" path in place.c / YUY2.c / rgb.c) is honoured,
 *     including its 8x8 chroma block column split.
 *   - 625/50 (PAL, IEC 61834) 4:2:0: field Y is 720 x 288; the already
 *     halved frame chroma grid is 360 x 288, and its even/odd chroma rows
 *     are delivered to field 0/1 respectively, giving 360 x 144 U/V
 *     planes per field.  The chroma destination row is derived from the
 *     chroma-grid coordinate (mb->y/2 + block row), never by halving the
 *     luma/field coordinate a second time.
 *
 * Plane descriptor: each plane names its own caller storage block
 * (data), a byte offset of the origin inside that block (offset), the
 * total block capacity in bytes (capacity) and an independent row stride
 * in bytes (pitch).  The decoder writes sample row r at
 *     data + offset + r * pitch + column
 * and requires pitch >= the plane's native row byte width and
 *     offset + (rows - 1) * pitch + row_bytes <= capacity.
 * All requested views are validated before any output byte is written, so
 * an undersized chroma plane can never leave a half-rendered field.
 *
 * As with dv_decode_full_frame(), call dv_parse_header() first and choose
 * dv_set_quality(dv, DV_QUALITY_BEST) (or at least a quality including
 * DV_QUALITY_COLOR) so all six blocks per macroblock are inverse-transformed
 * and the U/V planes carry colour.
 */

#define DV_FIELD_EVEN_ROWS 0   /* display rows 0,2,4,... */
#define DV_FIELD_ODD_ROWS  1   /* display rows 1,3,5,... */

typedef struct dv_field_plane_s {
  uint8_t *data;      /* caller-owned storage block (must be non-NULL) */
  size_t   offset;    /* byte offset of the plane origin from data */
  size_t   capacity;  /* total size in bytes of the block at data */
  int      pitch;     /* independent byte stride between field rows */
} dv_field_plane_t;

typedef struct dv_field_view_s {
  dv_field_plane_t y;  /* luma plane,   Y in [0,255] */
  dv_field_plane_t u;  /* Cb plane,     U in [0,255] */
  dv_field_plane_t v;  /* Cr plane,     V in [0,255] */
} dv_field_view_t;

/* Return the native per-field grid dimensions for the format currently
 * parsed on dv.  Either pointer may be NULL.  Returns 0 on success and
 * -1 if no header has been parsed / field is invalid. */
extern int          dv_field_grid_dimensions(const dv_decoder_t *dv, int field,
                                             int *y_width, int *y_height,
                                             int *c_width, int *c_height);

/* Decode one DV frame into field_even (parity 0) and/or field_odd
 * (parity 1).  A NULL view skips that field only; the whole frame is
 * still decoded.  Returns 0 on success, -1 for invalid arguments or
 * unparsed header, -2 if a requested plane is missing, has a pitch that
 * is too small or lacks capacity.  On any error no caller buffer is
 * modified. */
extern int          dv_decode_fields(dv_decoder_t *dv, const uint8_t *buffer,
                                     const dv_field_view_t *field_even,
                                     const dv_field_view_t *field_odd);

extern int          dv_decode_full_audio(dv_decoder_t *dv,
					  const uint8_t *buffer, int16_t **outbufs);
extern int          dv_set_audio_correction (dv_decoder_t *dv, int method);            
extern FILE         *dv_set_error_log (dv_decoder_t *dv, FILE *errfile);            
extern void         dv_report_video_error (dv_decoder_t *dv, uint8_t *data);

#define LIBDV_HAS_SAMPLE_CALCULATOR
extern int          dv_calculate_samples( dv_encoder_t *, int frequency, 
					  int frame_count );

/*@}*/

/** @addtogroup encoder
 *  @{
 */

extern dv_encoder_t *dv_encoder_new     (int rem_ntsc_setup, int clamp_luma,
	                  int clamp_chroma);
extern void         dv_encoder_free     (dv_encoder_t* dv_enc);
extern int          dv_encode_full_frame(dv_encoder_t *dv_enc, uint8_t **in,
					  dv_color_space_t color_space, uint8_t *out);
	
extern int          dv_encode_full_audio(dv_encoder_t *dv_enc, int16_t **pcm, 
					  int channels, int frequency, uint8_t *frame);
extern void         dv_encode_metadata(uint8_t *target, int isPAL, int is16x9,
					  time_t *datetime, int frame);
extern void         dv_encode_timecode(uint8_t *target, int isPAL, int frame);

/*@}*/

/** @addtogroup decoder
 *  @{
 */

/* Low level API */
extern int dv_parse_video_segment(dv_videosegment_t *seg, unsigned int quality);
extern void dv_decode_video_segment(dv_decoder_t *dv, dv_videosegment_t *seg, unsigned int quality);

extern void dv_render_video_segment_rgb(dv_decoder_t *dv, dv_videosegment_t *seg,
					uint8_t **pixels, int *pitches);

extern void dv_render_video_segment_yuv(dv_decoder_t *dv, dv_videosegment_t *seg, 
					uint8_t **pixels, int *pitches);

extern int dv_encode_videosegment( dv_encoder_t *dv_enc,
					dv_videosegment_t *videoseg, uint8_t *vsbuffer);

/* ---------------------------------------------------------------------------
 */
extern int dv_set_quality (dv_decoder_t *dv, int quality),
           dv_is_PAL (dv_decoder_t *dv);

/* ---------------------------------------------------------------------------
 * functions based on vaux data
 * return value: <0 unknown, 0 no, >0 yes
 */
extern int dv_frame_changed (dv_decoder_t *dv),
           dv_frame_is_color (dv_decoder_t *dv),
           dv_system_50_fields (dv_decoder_t *dv),
           dv_format_normal (dv_decoder_t *dv),
           dv_format_wide (dv_decoder_t *dv),
           dv_format_letterbox (dv_decoder_t *dv),
           dv_is_progressive (dv_decoder_t *dv),
           dv_get_vaux_pack (dv_decoder_t *dv, uint8_t pack_id, uint8_t *pack_data);

/* ---------------------------------------------------------------------------
 * functions based on ssyb data
 * return value: 0 not-present, >0 ok
 */
extern int dv_get_timestamp (dv_decoder_t *dv, char *tstprt),
           dv_get_recording_datetime (dv_decoder_t *dv, char *dtptr),
           dv_get_timestamp_int (dv_decoder_t *dv, int *timestamp),
           dv_get_recording_datetime_tm (dv_decoder_t *dv, struct tm *rec_dt),
           dv_get_ssyb_pack (dv_decoder_t *dv, uint8_t pack_id, uint8_t *pack_data);

/* ---------------------------------------------------------------------------
 * functions based on aaux data
 */
extern int dv_is_new_recording (dv_decoder_t *dv, const uint8_t *buffer),
		   dv_is_normal_speed (dv_decoder_t *dv),
           dv_set_mixing_level (dv_decoder_t *dv, int new_value);

/* ---------------------------------------------------------------------------
 * audio query functions
 */
extern int dv_get_num_samples (dv_decoder_t *dv),
           dv_get_num_channels (dv_decoder_t *dv),
           dv_get_raw_samples (dv_decoder_t *dv, int chan),
           dv_is_4ch (dv_decoder_t *dv),
           dv_get_frequency (dv_decoder_t *dv);

#ifdef __cplusplus
}
#endif

#endif // DV_H 

/*@}*/
