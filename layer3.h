/*
 * libmad - MPEG audio decoder library
 * Copyright (C) 2000-2004 Underbit Technologies, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * $Id: layer3.h,v 1.10 2004/01/23 09:41:32 rob Exp $
 */

# ifndef LIBMAD_LAYER3_H
# define LIBMAD_LAYER3_H

# include "stream.h"
# include "frame.h"
# include "bit.h"

/*
 * Observation hooks injected by the granule pull build. When the build
 * does not force-include a header defining them, they compile to nothing
 * so the library remains usable on its own.
 */
# ifndef MAD_GRANULE_SPECTRAL_BEGIN
#  define MAD_GRANULE_SPECTRAL_BEGIN()	/* nothing */
# endif
# ifndef MAD_GRANULE_SYNTH_BEGIN
#  define MAD_GRANULE_SYNTH_BEGIN()	/* nothing */
# endif

int mad_layer_III(struct mad_stream *, struct mad_frame *);

/*
 * Layer III side information plus the suspended state of a frame whose
 * main_data is decoded one granule at a time. The structure is large but
 * has constant size, which keeps the granule decoder's memory footprint
 * independent of stream length.
 */
struct mad_layer3_sideinfo {
  unsigned int main_data_begin;
  unsigned int private_bits;

  unsigned char scfsi[2];

  struct mad_layer3_granule {
    struct mad_layer3_channel {
      /* from side info */
      unsigned short part2_3_length;
      unsigned short big_values;
      unsigned short global_gain;
      unsigned short scalefac_compress;

      unsigned char flags;
      unsigned char block_type;
      unsigned char table_select[3];
      unsigned char subblock_gain[3];
      unsigned char region0_count;
      unsigned char region1_count;

      /* from main_data */
      unsigned char scalefac[39];	/* scalefac_l and/or scalefac_s */
    } ch[2];
  } gr[2];
};

struct mad_layer3_context {
  struct mad_layer3_sideinfo si;	/* frame side information */

  struct mad_bitptr ptr;		/* main_data read position */
  int bits_left;			/* main_data bits not yet consumed */
  unsigned int data_bitlen;		/* sum of part2_3_length values */
  unsigned int nch;			/* channels in this frame */
  unsigned int ngr;			/* granules in this frame (1 or 2) */
  unsigned int gr;			/* next granule to decode */
  unsigned int md_len;			/* total main_data length in bytes */
};

/*
 * Decode the side information of one Layer III frame from the bitstream
 * positioned after the header/CRC word. si_len is the side information
 * length in bytes; it is also used to validate the remaining frame size
 * and to extend the header CRC word. A nonzero return is the mad_error
 * describing the first structural failure encountered.
 */
enum mad_error mad_layer3_sideinfo(struct mad_stream *, struct mad_frame *,
				   struct mad_layer3_context *);

/*
 * Decode exactly one granule (scalefactors, Huffman, joint stereo,
 * IMDCT, overlap-add and frequency inversion) through the shared core,
 * advancing the context so a later call continues with the next granule.
 * A nonzero return is the mad_error that the full-frame entry would have
 * latched for this frame; any granule already completed stays delivered.
 */
enum mad_error mad_layer3_granule(struct mad_layer3_context *,
				  struct mad_frame *);

# endif
