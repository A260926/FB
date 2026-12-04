/*
 *  fieldplane.h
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
 */

/* Field-planar decoding: the two interlaced fields are rendered into
 * independent, half-height Y/Cb/Cr plane views.  Everything in here is
 * scalar; the packed YUY2/YV12/RGB render paths are untouched.
 */

#ifndef DV_FIELDPLANE_H
#define DV_FIELDPLANE_H

#include "dv_types.h"
#include "dv.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Build the clamping lookup tables (forwarded from dv_init). */
extern void dv_field_init(int clamp_luma, int clamp_chroma);

/* Validate every view that the requested field(s) will touch.  Returns
 * DV_FIELD_OK when all writes stay inside the declared storage,
 * DV_FIELD_ERR_ARG for malformed arguments and DV_FIELD_ERR_CAPACITY
 * when a plane view is too small.  Never writes to any view. */
extern int dv_field_check_views(dv_decoder_t *dv,
                                dv_field_planes_t *fields, int which);

/* Render one placed, inverse-transformed macroblock into the field
 * plane views.  The macroblock keeps its frame-relative placement
 * (mb->x/mb->y); rows are split onto the field rasters by display line
 * parity. */
extern void dv_field_render_macroblock(dv_decoder_t *dv,
                                       dv_macroblock_t *mb,
                                       dv_field_planes_t *fields,
                                       int which);

#ifdef __cplusplus
}
#endif

#endif // DV_FIELDPLANE_H
