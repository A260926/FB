/*
 *  fieldplane.c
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

/* Field-planar decoder back end.  Two independent half-height sets of
 * Y/Cb/Cr planes are filled directly from the inverse-transformed
 * macroblocks, splitting display lines by parity.  No upsampling, line
 * doubling, interpolation or time reordering happens here. */

#if HAVE_CONFIG_H
# include <config.h>
#endif

#include <stddef.h>

#include "fieldplane.h"

/* Signed-to-unsigned clamping tables, same convention as YV12.c. */
static unsigned char real_uvlut[256], *uvlut;
static unsigned char real_ylut[768],  *ylut;

void
dv_field_init(int clamp_luma, int clamp_chroma)
{
	int i, value;

	uvlut = real_uvlut + 128;	/* index -128 .. 127 */
	for (i = -128; i < 128; ++i) {
		value = i + 128;
		if (clamp_chroma == TRUE)
			value = CLAMP(value, 16, 240);
		uvlut[i] = (unsigned char)value;
	}

	ylut = real_ylut + 256;		/* index -256 .. 511 */
	for (i = -256; i < 512; ++i) {
		value = i + 128;
		if (clamp_luma == TRUE)
			value = CLAMP(value, 16, 235);
		else
			value = CLAMP(value, 0, 255);
		ylut[i] = (unsigned char)value;
	}
}

/* ---------------------------------------------------------------------------
 * Capacity checking.  Every view that could be touched is validated up
 * front, before the decode loop writes a single byte.
 */
static int
field_plane_fits(const dv_field_plane_t *p, int rows, int cols)
{
	if (p->data == NULL || p->pitch < cols || rows <= 0)
		return 0;
	if (p->offset > p->length)
		return 0;
	/* byte offset of the last sample that would be written */
	if ((size_t)(rows - 1) * (size_t)p->pitch + (size_t)cols
	    > p->length - p->offset)
		return 0;
	return 1;
}

int
dv_field_check_views(dv_decoder_t *dv, dv_field_planes_t *fields, int which)
{
	const dv_field_plane_t *y, *cb, *cr;
	int f, color;
	int luma_rows, luma_cols;
	int chroma_rows, chroma_cols;

	if (dv == NULL || fields == NULL)
		return DV_FIELD_ERR_ARG;
	if (which != DV_FIELD_BOTH && which != DV_FIELD_EVEN &&
	    which != DV_FIELD_ODD)
		return DV_FIELD_ERR_ARG;
	if (dv->sampling != e_dv_sample_411 &&
	    dv->sampling != e_dv_sample_420)
		return DV_FIELD_ERR_ARG;

	luma_rows = dv->height / 2;
	luma_cols = dv->width;
	if (dv->sampling == e_dv_sample_411) {
		/* NTSC: chroma keeps the full field height, 1 sample per
		 * four horizontal luma samples. */
		chroma_rows = dv->height / 2;
		chroma_cols = dv->width / 4;
	} else {
		/* PAL 4:2:0: chroma already halved in both directions, so
		 * the field grid is halved once more vertically only. */
		chroma_rows = dv->height / 4;
		chroma_cols = dv->width / 2;
	}

	color = (dv->quality & DV_QUALITY_COLOR) ? 1 : 0;

	for (f = 0; f < 2; ++f) {
		if ((f == 0 && which == DV_FIELD_ODD) ||
		    (f == 1 && which == DV_FIELD_EVEN))
			continue;
		y  = &fields->y[f];
		cb = &fields->cb[f];
		cr = &fields->cr[f];
		if (!field_plane_fits(y, luma_rows, luma_cols))
			return DV_FIELD_ERR_CAPACITY;
		if (color) {
			if (!field_plane_fits(cb, chroma_rows, chroma_cols) ||
			    !field_plane_fits(cr, chroma_rows, chroma_cols))
				return DV_FIELD_ERR_CAPACITY;
		}
	}
	return DV_FIELD_OK;
}

/* ---------------------------------------------------------------------------
 * Plane writes.  Rows are addressed through the caller supplied pitch
 * and storage offset; dv_field_check_views has already proved them safe.
 */
static inline unsigned char
field_y(dv_coeff_t v)
{
	return ylut[CLAMP(v, -256, 511)];
}

static inline unsigned char
field_c(dv_coeff_t v)
{
	return uvlut[CLAMP(v, -128, 127)];
}

static inline int
field_active(int which, int frame_row)
{
	int parity = frame_row & 1;	/* 0 = even field, 1 = odd field */
	if (which == DV_FIELD_BOTH)
		return 1;
	return which == DV_FIELD_EVEN ? (parity == 0) : (parity == 1);
}

static inline void
put_y(const dv_field_plane_t *p, int field, int field_row, int col,
      unsigned char v)
{
	p[field].data[p[field].offset +
	              (size_t)field_row * p[field].pitch + col] = v;
}

static inline void
put_c(const dv_field_plane_t *p, int field, int field_row, int col,
      unsigned char v)
{
	p[field].data[p[field].offset +
	              (size_t)field_row * p[field].pitch + col] = v;
}

/* Copy one 8x8 luma block sitting at frame position (bx, by). */
static void
render_y_block(const dv_field_plane_t *yplanes, int which,
               const dv_coeff_t *coeffs, int bx, int by)
{
	int r, c;
	for (r = 0; r < 8; ++r) {
		int frame_row = by + r;
		if (!field_active(which, frame_row))
			continue;
		int field = frame_row & 1;
		int field_row = frame_row >> 1;
		const dv_coeff_t *row = coeffs + r * 8;
		for (c = 0; c < 8; ++c)
			put_y(yplanes, field, field_row, bx + c,
			      field_y(row[c]));
	}
}

/* NTSC 4:1:1, normal (non right-edge) macroblock.  Each chroma block is
 * an 8x8 array: block row r follows frame luma row y+r and the eight
 * samples cover frame columns x..x+31 in steps of four. */
static void
render_411_chroma(const dv_field_plane_t *cbplanes,
                  const dv_field_plane_t *crplanes, int which,
                  dv_macroblock_t *mb)
{
	int r, c;
	int chroma_col0 = mb->x / 4;

	for (r = 0; r < 8; ++r) {
		int frame_row = mb->y + r;
		if (!field_active(which, frame_row))
			continue;
		int field = frame_row & 1;
		int field_row = frame_row >> 1;
		for (c = 0; c < 8; ++c) {
			put_c(crplanes, field, field_row, chroma_col0 + c,
			      field_c(mb->b[4].coeffs[r * 8 + c]));
			put_c(cbplanes, field, field_row, chroma_col0 + c,
			      field_c(mb->b[5].coeffs[r * 8 + c]));
		}
	}
}

/* NTSC 4:1:1 right-edge macroblock placement.  The 8x8 chroma blocks
 * interleave the two 16-line strips exactly as dv_mb411_right_YUY2 reads
 * them: strip s, block row r uses coeffs [s*4 + 8*r .. +3] and feeds
 * frame columns 704..719 (chroma columns 176..179). */
static void
render_411_right_chroma(const dv_field_plane_t *cbplanes,
                        const dv_field_plane_t *crplanes, int which,
                        dv_macroblock_t *mb)
{
	int s, r, c;
	int chroma_col0 = mb->x / 4;	/* 176 for the x=704 edge macroblock */

	for (s = 0; s < 2; ++s) {
		for (r = 0; r < 8; ++r) {
			int frame_row = mb->y + s * 8 + r;
			if (!field_active(which, frame_row))
				continue;
			int field = frame_row & 1;
			int field_row = frame_row >> 1;
			int base = s * 4 + 8 * r;
			for (c = 0; c < 4; ++c) {
				put_c(crplanes, field, field_row, chroma_col0 + c,
				      field_c(mb->b[4].coeffs[base + c]));
				put_c(cbplanes, field, field_row, chroma_col0 + c,
				      field_c(mb->b[5].coeffs[base + c]));
			}
		}
	}
}

/* PAL 4:2:0 macroblock.  The 8x8 chroma blocks already live on the
 * halved chroma grid: block row r is frame chroma row y/2+r and block
 * column c is frame chroma column x/2+c.  Even and odd chroma lines are
 * deinterleaved onto the two field grids (each a quarter of the frame
 * height); the luma coordinates are not halved again horizontally. */
static void
render_420_chroma(const dv_field_plane_t *cbplanes,
                  const dv_field_plane_t *crplanes, int which,
                  dv_macroblock_t *mb)
{
	int r, c;
	int chroma_col0 = mb->x / 2;
	int chroma_row0 = mb->y / 2;

	for (r = 0; r < 8; ++r) {
		int frame_chroma_row = chroma_row0 + r;
		/* even chroma line serves the even field, odd line the
		 * odd field, on that field's own half-height grid */
		int field = frame_chroma_row & 1;
		if (which != DV_FIELD_BOTH &&
		    field != (which == DV_FIELD_EVEN ? 0 : 1))
			continue;
		int field_row = frame_chroma_row >> 1;
		for (c = 0; c < 8; ++c) {
			put_c(crplanes, field, field_row, chroma_col0 + c,
			      field_c(mb->b[4].coeffs[r * 8 + c]));
			put_c(cbplanes, field, field_row, chroma_col0 + c,
			      field_c(mb->b[5].coeffs[r * 8 + c]));
		}
	}
}

void
dv_field_render_macroblock(dv_decoder_t *dv, dv_macroblock_t *mb,
                           dv_field_planes_t *fields, int which)
{
	int color = (dv->quality & DV_QUALITY_COLOR) ? 1 : 0;

	if (dv->sampling == e_dv_sample_411) {
		if (mb->x >= 704) {
			/* right edge: two rows of two 8x8 luma blocks */
			render_y_block(fields->y, which, mb->b[0].coeffs,
			               mb->x, mb->y);
			render_y_block(fields->y, which, mb->b[1].coeffs,
			               mb->x + 8, mb->y);
			render_y_block(fields->y, which, mb->b[2].coeffs,
			               mb->x, mb->y + 8);
			render_y_block(fields->y, which, mb->b[3].coeffs,
			               mb->x + 8, mb->y + 8);
			if (color)
				render_411_right_chroma(fields->cb, fields->cr,
				                        which, mb);
		} else {
			/* normal: four 8x8 luma blocks side by side */
			int b;
			for (b = 0; b < 4; ++b)
				render_y_block(fields->y, which,
				               mb->b[b].coeffs,
				               mb->x + 8 * b, mb->y);
			if (color)
				render_411_chroma(fields->cb, fields->cr,
				                  which, mb);
		}
	} else {
		/* 4:2:0: four 8x8 luma blocks in a 2x2 arrangement */
		render_y_block(fields->y, which, mb->b[0].coeffs,
		               mb->x, mb->y);
		render_y_block(fields->y, which, mb->b[1].coeffs,
		               mb->x + 8, mb->y);
		render_y_block(fields->y, which, mb->b[2].coeffs,
		               mb->x, mb->y + 8);
		render_y_block(fields->y, which, mb->b[3].coeffs,
		               mb->x + 8, mb->y + 8);
		if (color)
			render_420_chroma(fields->cb, fields->cr, which, mb);
	}
}
