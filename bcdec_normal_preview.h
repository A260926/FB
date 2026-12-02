/* bcdec_normal_preview.h - v1.0
   BC5 normal-map preview helper for bcdec (bcdec.h)

   Decodes one 4x4 BC5 block as tangent-space normals, rebuilds the
   non-negative Z component, transforms every direction from its per-pixel
   tangent frame (surface normal N, tangent T and the UV handedness) into
   preview space, and can optionally summarize the block with the vector
   average of the valid directions, so tools can flag blocks whose
   directions cancel each other out.

   The BC5 decoding itself is shared with the stock production decoder
   (bcdec_bc5_float), therefore this header requires BCDEC_BC4BC5_PRECISE.
   Only the C math library is used (sqrtf, fabsf, isfinite).

   Usage - in exactly one translation unit:
      #define BCDEC_BC4BC5_PRECISE
      #define BCDEC_IMPLEMENTATION
      #include "bcdec.h"
      #define BCDEC_NORMAL_PREVIEW_IMPLEMENTATION
      #include "bcdec_normal_preview.h"

   Every other translation unit includes both headers without the
   IMPLEMENTATION defines. The original bcdec entry points and its
   compile-time options keep working exactly as before.

   All row pitches are in bytes. Only the 4 used pixels of every row are
   read (frames) or written (directions, status): padding bytes are never
   interpreted as input data and are left untouched in the output.

   Same license as bcdec.h (MIT / Unlicense - see bcdec.h).
*/

#ifndef BCDEC_NORMAL_PREVIEW_HEADER_INCLUDED
#define BCDEC_NORMAL_PREVIEW_HEADER_INCLUDED

#if !defined(BCDEC_BC4BC5_PRECISE)
#error "bcdec_normal_preview.h requires BCDEC_BC4BC5_PRECISE (it decodes through bcdec_bc5_float)"
#endif

/* bcdec.h keeps its implementation section outside of its include guard,
   so only pull it in when it has not been included yet */
#if !defined(BCDEC_HEADER_INCLUDED)
#include "bcdec.h"
#endif

/* per-pixel status bits (pixelStatus output) */
#define BCDEC_NP_STATUS_OK              0x00    /* valid direction                       */
#define BCDEC_NP_STATUS_ZERO_NORMAL     0x01    /* N is near-zero or not finite          */
#define BCDEC_NP_STATUS_ZERO_TANGENT    0x02    /* T is near-zero after removing the N
                                                   component, or not finite             */
#define BCDEC_NP_STATUS_BAD_HANDEDNESS  0x04    /* handedness is not finite or |h| < 0.5 */

/* bcdec_np_block_info::flags bits */
#define BCDEC_NP_BLOCK_CANCELLED        0x01    /* valid pixels exist, but their preview
                                                   directions cancel each other out     */

typedef struct bcdec_np_frame {
    float normal[3];        /* surface normal N, does not have to be normalized */
    float tangent[3];       /* tangent T, the N component is removed before use */
    float handedness;       /* UV handedness +1.0f/-1.0f, only the sign is used */
} bcdec_np_frame;

typedef struct bcdec_np_block_info {
    float direction[3];     /* normalized vector average of the valid preview
                               directions, (0, 0, 1) when undefined */
    float average_length;   /* length of the vector average, 0..1; near zero
                               means the valid directions cancel out */
    int   valid_count;      /* number of pixels with BCDEC_NP_STATUS_OK */
    int   flags;            /* BCDEC_NP_BLOCK_* bits */
} bcdec_np_block_info;

/* bcdec_bc5_normal_preview - decode one 4x4 BC5 block into 4x4 float[3]
   preview-space directions.

   compressedBlock        - 16 bytes of BC5 data (BCDEC_BC5_BLOCK_SIZE)
   decompressedDirections - receives 4x4 float[3] directions,
                            destinationPitchBytes is the row pitch in bytes
   frames                 - 4x4 per-pixel tangent frames, framePitchBytes is
                            the row pitch in bytes
   pixelStatus            - optional (may be NULL), receives 4x4
                            BCDEC_NP_STATUS_* bytes, statusPitchBytes is the
                            row pitch in bytes
   blockInfo              - optional (may be NULL), receives the block summary
   isSigned               - nonzero: signed BC5, the decoded [-1,1] values are
                            used as XY directly; zero: unsigned BC5, the
                            decoded [0,1] values are remapped with v*2-1

   Z is rebuilt as sqrt(1 - x*x - y*y); when XY lies outside the unit
   circle it is scaled back onto the boundary and Z is zero.

   Pixels with a near-zero N, a near-zero T (after removing the N
   component) or an invalid handedness are flagged in pixelStatus and still
   produce a finite, unit-length fallback direction (the normalized N when
   it is usable, otherwise the canonical (0, 0, 1)); fallback directions
   are excluded from the block average. The average is taken AFTER the
   tangent-frame transform, so directions mirrored by their frames cancel
   out exactly as they do on screen; valid_count == 0 (no usable pixel) is
   reported separately from directions that cancel each other out
   (BCDEC_NP_BLOCK_CANCELLED).
*/
BCDECDEF void bcdec_bc5_normal_preview(const void* compressedBlock,
                                       void* decompressedDirections, int destinationPitchBytes,
                                       const bcdec_np_frame* frames, int framePitchBytes,
                                       unsigned char* pixelStatus, int statusPitchBytes,
                                       bcdec_np_block_info* blockInfo,
                                       int isSigned);

#endif /* BCDEC_NORMAL_PREVIEW_HEADER_INCLUDED */


#ifdef BCDEC_NORMAL_PREVIEW_IMPLEMENTATION

#include <math.h>

#ifndef BCDEC_NP_EPSILON
#define BCDEC_NP_EPSILON 1e-6f    /* near-zero threshold for vector lengths */
#endif

static float bcdec__np_dot3(const float* a, const float* b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static int bcdec__np_finite3(const float* v) {
    return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}

/* Transforms one tangent-space normal (tx, ty, tz) with one tangent frame.
   Always writes a finite unit-length direction and a BCDEC_NP_STATUS_* mask. */
static void bcdec__np_transform_pixel(const bcdec_np_frame* frame,
                                      float tx, float ty, float tz,
                                      float* outDirection, unsigned char* outStatus) {
    float n[3] = { 0.0f, 0.0f, 1.0f };
    float t[3] = { 1.0f, 0.0f, 0.0f };
    float b[3], d[3];
    float nl2, tl2, dl2, il, dt, hs;
    unsigned char status = BCDEC_NP_STATUS_OK;

    /* the normal must be finite and long enough to normalize */
    nl2 = bcdec__np_dot3(frame->normal, frame->normal);
    if (!bcdec__np_finite3(frame->normal) || !(nl2 >= BCDEC_NP_EPSILON * BCDEC_NP_EPSILON)) {
        status |= BCDEC_NP_STATUS_ZERO_NORMAL;
    } else {
        il = 1.0f / sqrtf(nl2);
        n[0] = frame->normal[0] * il;
        n[1] = frame->normal[1] * il;
        n[2] = frame->normal[2] * il;
    }

    /* the tangent loses its N component before it builds an axis */
    if (!bcdec__np_finite3(frame->tangent)) {
        status |= BCDEC_NP_STATUS_ZERO_TANGENT;
    } else if (!(status & BCDEC_NP_STATUS_ZERO_NORMAL)) {
        dt = bcdec__np_dot3(frame->tangent, n);
        t[0] = frame->tangent[0] - n[0] * dt;
        t[1] = frame->tangent[1] - n[1] * dt;
        t[2] = frame->tangent[2] - n[2] * dt;
        tl2 = bcdec__np_dot3(t, t);
        if (!(tl2 >= BCDEC_NP_EPSILON * BCDEC_NP_EPSILON)) {
            status |= BCDEC_NP_STATUS_ZERO_TANGENT;
        } else {
            il = 1.0f / sqrtf(tl2);
            t[0] *= il;
            t[1] *= il;
            t[2] *= il;
        }
    } else {
        /* no usable normal to project against, judge the raw tangent */
        tl2 = bcdec__np_dot3(frame->tangent, frame->tangent);
        if (!(tl2 >= BCDEC_NP_EPSILON * BCDEC_NP_EPSILON)) {
            status |= BCDEC_NP_STATUS_ZERO_TANGENT;
        }
    }

    /* only the sign of the handedness is used, but it has to be a real sign */
    hs = frame->handedness;
    if (!isfinite(hs) || fabsf(hs) < 0.5f) {
        status |= BCDEC_NP_STATUS_BAD_HANDEDNESS;
    }

    if (outStatus) {
        *outStatus = status;
    }

    if (BCDEC_NP_STATUS_OK == status) {
        /* the other axis comes from the handedness: B = sign(h) * (N x T) */
        hs = (hs >= 0.0f) ? 1.0f : -1.0f;
        b[0] = hs * (n[1] * t[2] - n[2] * t[1]);
        b[1] = hs * (n[2] * t[0] - n[0] * t[2]);
        b[2] = hs * (n[0] * t[1] - n[1] * t[0]);

        d[0] = t[0] * tx + b[0] * ty + n[0] * tz;
        d[1] = t[1] * tx + b[1] * ty + n[1] * tz;
        d[2] = t[2] * tx + b[2] * ty + n[2] * tz;

        dl2 = bcdec__np_dot3(d, d);
        if (dl2 >= BCDEC_NP_EPSILON * BCDEC_NP_EPSILON) {
            il = 1.0f / sqrtf(dl2);
            outDirection[0] = d[0] * il;
            outDirection[1] = d[1] * il;
            outDirection[2] = d[2] * il;
        } else {
            /* cannot happen with an orthonormal frame, stay finite anyway */
            outDirection[0] = n[0];
            outDirection[1] = n[1];
            outDirection[2] = n[2];
        }
    } else if (!(status & BCDEC_NP_STATUS_ZERO_NORMAL)) {
        /* broken frame but a valid surface normal: show the plain normal */
        outDirection[0] = n[0];
        outDirection[1] = n[1];
        outDirection[2] = n[2];
    } else {
        /* nothing usable: canonical finite "up" */
        outDirection[0] = 0.0f;
        outDirection[1] = 0.0f;
        outDirection[2] = 1.0f;
    }
}

BCDECDEF void bcdec_bc5_normal_preview(const void* compressedBlock,
                                       void* decompressedDirections, int destinationPitchBytes,
                                       const bcdec_np_frame* frames, int framePitchBytes,
                                       unsigned char* pixelStatus, int statusPitchBytes,
                                       bcdec_np_block_info* blockInfo,
                                       int isSigned) {
    float xy[4 * 4 * 2];
    float sum[3] = { 0.0f, 0.0f, 0.0f };
    float d[3];
    unsigned char status;
    int i, j, valid = 0;
    float x, y, z, d2, il;

    /* both channels are decoded by the stock bcdec production decoder;
       its float pitch is in floats, 4 pixels * 2 components = 8 */
    bcdec_bc5_float(compressedBlock, xy, 8, isSigned);

    for (i = 0; i < 4; ++i) {
        const bcdec_np_frame* frameRow = (const bcdec_np_frame*)((const unsigned char*)frames + i * framePitchBytes);
        float* outRow = (float*)((unsigned char*)decompressedDirections + i * destinationPitchBytes);
        unsigned char* statusRow = pixelStatus ? ((unsigned char*)pixelStatus + i * statusPitchBytes) : (unsigned char*)0;

        for (j = 0; j < 4; ++j) {
            x = xy[i * 8 + j * 2 + 0];
            y = xy[i * 8 + j * 2 + 1];
            if (!isSigned) {    /* unsigned BC5: [0,1] -> [-1,1] */
                x = x * 2.0f - 1.0f;
                y = y * 2.0f - 1.0f;
            }

            /* rebuild the non-negative Z; out-of-circle XY is scaled
               back onto the boundary and gets Z = 0 */
            d2 = x * x + y * y;
            if (d2 > 1.0f) {
                il = 1.0f / sqrtf(d2);
                x *= il;
                y *= il;
                z = 0.0f;
            } else {
                z = sqrtf(1.0f - d2);
            }

            bcdec__np_transform_pixel(frameRow + j, x, y, z, d, &status);

            outRow[j * 3 + 0] = d[0];
            outRow[j * 3 + 1] = d[1];
            outRow[j * 3 + 2] = d[2];
            if (statusRow) {
                statusRow[j] = status;
            }

            if (BCDEC_NP_STATUS_OK == status) {
                sum[0] += d[0];
                sum[1] += d[1];
                sum[2] += d[2];
                ++valid;
            }
        }
    }

    if (blockInfo) {
        blockInfo->valid_count = valid;
        blockInfo->flags = 0;
        if (valid > 0) {
            float mean[3];
            float len;
            mean[0] = sum[0] / (float)valid;
            mean[1] = sum[1] / (float)valid;
            mean[2] = sum[2] / (float)valid;
            len = sqrtf(bcdec__np_dot3(mean, mean));
            blockInfo->average_length = len;
            if (len >= BCDEC_NP_EPSILON) {
                il = 1.0f / len;
                blockInfo->direction[0] = mean[0] * il;
                blockInfo->direction[1] = mean[1] * il;
                blockInfo->direction[2] = mean[2] * il;
            } else {
                /* valid directions that cancel each other out */
                blockInfo->direction[0] = 0.0f;
                blockInfo->direction[1] = 0.0f;
                blockInfo->direction[2] = 1.0f;
                blockInfo->flags |= BCDEC_NP_BLOCK_CANCELLED;
            }
        } else {
            /* no valid directions at all - not the same as cancelled */
            blockInfo->average_length = 0.0f;
            blockInfo->direction[0] = 0.0f;
            blockInfo->direction[1] = 0.0f;
            blockInfo->direction[2] = 1.0f;
        }
    }
}

#endif /* BCDEC_NORMAL_PREVIEW_IMPLEMENTATION */
