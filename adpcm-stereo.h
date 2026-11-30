////////////////////////////////////////////////////////////////////////////
//                           **** ADPCM-XQ ****                           //
//                  Xtreme Quality ADPCM Encoder/Decoder                  //
//                    Copyright (c) 2024 David Bryant.                    //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// Optional joint stereo beam search for the 4-bit IMA-ADPCM encoder.
//
// The public entry point adpcm_set_stereo_beam() is declared in adpcm-lib.h.
// When enabled, a stereo context encodes every 4-bit block with a joint beam
// search over left/right nibble pairs instead of running the per-channel
// lookahead independently. The emitted bitstream is still standard 4-bit
// IMA-ADPCM, so stock decoders work unchanged.
//
// The search reuses the production reconstruction and noise-shaping state
// from adpcm-lib-internal.h; trial paths never touch the committed context.

#ifndef ADPCM_STEREO_H_
#define ADPCM_STEREO_H_

#include "adpcm-lib.h"

// Enable (width 1..64, depth 1..8, side_weight 1..8) or disable (all zero)
// the joint stereo beam search on a stereo context. See adpcm-lib.h for the
// full contract; implemented in adpcm-stereo.c.
int adpcm_set_stereo_beam (void *ctx, unsigned width, unsigned depth, unsigned side_weight);

#endif /* ADPCM_STEREO_H_ */
