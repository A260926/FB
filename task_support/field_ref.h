/*
 * field_ref.h - reference oracles for the dv_decode_fields() tests/example.
 *
 * The oracle is the *existing* full-frame decoder output, sampled on the
 * same independent parity grids that the new field entry writes:
 *
 *  - Y (both standards) and NTSC 4:1:1 U/V come from a packed YUY2 frame
 *    produced by dv_decode_full_frame(e_dv_color_yuv).  In YUY2 the Y byte
 *    of pixel x always lives at rowbase + 2*x; a 4:1:1 chroma sample at
 *    chroma column xc (one sample per 4 luma pixels) lives at
 *    rowbase + 8*xc + 1 (Cb) / +3 (Cr).
 *
 *  - PAL 4:2:0 U/V come from a full-frame planar YV12-order reference
 *    built with the shipped dv_mb420_YV12() renderer (the same planar
 *    full-frame path used by YUV_420_USE_YV12 builds).  Its chroma grid is
 *    360x288 and parity-splitting its rows is exactly the field mapping.
 */
#ifndef TASK_FIELD_REF_H
#define TASK_FIELD_REF_H

#include <stdint.h>
#include <stddef.h>
#include "libdv/dv.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FR_NTSC_FRAME_SIZE 120000u
#define FR_PAL_FRAME_SIZE  144000u

/* Read exactly one DV frame from path.  Returns a malloc'd buffer of
 * FR_NTSC/PAL_FRAME_SIZE bytes (size_out receives it) or NULL. */
uint8_t *fr_load_frame(const char *path, size_t *size_out);

/* Decode the frame into a fresh 720*H*2 YUY2 buffer (tight pitch).
 * The decoder must already have dv_parse_header() + dv_set_quality(). */
uint8_t *fr_decode_yuy2(dv_decoder_t *dec, const uint8_t *stream, int height);

/* Full-frame planar reference in YV12 byte order: y is W*H (pitch W),
 * v is (W/2)*(H/2) holding mb->b[4] = Cr, u holds mb->b[5] = Cb. */
typedef struct {
    int width, height;
    uint8_t *y;
    uint8_t *u; /* Cb = macroblock block 5 */
    uint8_t *v; /* Cr = macroblock block 4 */
} fr_planar_t;

/* Walk every segment with the public low-level API and render each
 * macroblock through the existing dv_mb420_YV12() planar renderer.
 * Only valid for e_dv_sample_420 (PAL).  Returns 0 on success. */
int fr_decode_planar_420(dv_decoder_t *dec, const uint8_t *stream,
                         fr_planar_t *out);
void fr_planar_free(fr_planar_t *p);

/* Number of bytes that differ between a delivered field view and the
 * independent-grid sampling of the full-frame reference.  When
 * report != NULL, up to 12 mismatches are printed through report().
 * Returns the mismatch count (SIZE_MAX on unsupported layout). */
size_t fr_compare_field(const dv_decoder_t *dec, int parity,
                         const dv_field_view_t *view,
                         const uint8_t *yuy2, const fr_planar_t *planar,
                         void (*report)(const char *));

/* Expected native per-field plane sizes for the decoder format. */
void fr_field_sizes(const dv_decoder_t *dec,
                    int *yw, int *yh, int *cw, int *ch);

#ifdef __cplusplus
}
#endif

#endif /* TASK_FIELD_REF_H */
