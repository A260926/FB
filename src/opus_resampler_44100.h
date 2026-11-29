/* Copyright (c) 2026 Xiph.Org Foundation
   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

   - Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
   OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/* 44.1 kHz output rate support.

   The 44.1 kHz decoders keep an ordinary 48 kHz codec internally and convert
   its float output through the causal 64-tap polyphase FIR defined for this
   mode. The conversion clock is shared by every channel, never resets on
   packet boundaries and keeps a strictly bounded amount of state: the running
   source/output frame counters plus 64 source frames of history per channel.
   No heap allocation is performed while decoding. */

#ifndef OPUS_RESAMPLER_44100_H
#define OPUS_RESAMPLER_44100_H

#include "opus.h"
#include "arch.h"

/* The mode needs the float API and a floating-point build. */
#if defined(DISABLE_FLOAT_API) || defined(FIXED_POINT)
#define OPUS_R44100_AVAILABLE 0
#else
#define OPUS_R44100_AVAILABLE 1
#endif

#define OPUS_R44100_RATE 44100
#define OPUS_R44100_NATIVE_RATE 48000
/* Source frames accumulated per output frame, as a reduced fraction. */
#define OPUS_R44100_NUM 160
#define OPUS_R44100_DEN 147
#define OPUS_R44100_TAPS 64
#define OPUS_R44100_PHASES 147
/* Largest packet the codec can deliver (120 ms at 48 kHz). */
#define OPUS_R44100_MAX_SRC_FRAMES 5760
/* Largest output block derived from it, plus rounding slack. */
#define OPUS_R44100_MAX_OUT_FRAMES 5300

/* Returns 1 when Fs selects the 44.1 kHz output mode, 0 otherwise. */
static OPUS_INLINE int opus_r44100_enabled(opus_int32 Fs)
{
   return Fs == OPUS_R44100_RATE;
}

typedef struct OpusResampler44100 {
   /* Number of 48 kHz source frames successfully delivered so far. */
   opus_int64 src_count;
   /* Number of 44.1 kHz output frames produced so far. */
   opus_int64 out_count;
   int channels;
   /* 64 most recent source frames per channel, ring indexed modulo the taps. */
   float history[2][OPUS_R44100_TAPS];
} OpusResampler44100;

/* Number of output frames that would be produced once src_frames more source
   frames have been delivered, without advancing any state. */
int opus_r44100_frames_for(const OpusResampler44100 *st, int src_frames);

/* Total output frames corresponding to src_frames of source material. */
int opus_r44100_total_frames(opus_int64 src_frames);

void opus_r44100_init(OpusResampler44100 *st, int channels);
void opus_r44100_reset(OpusResampler44100 *st);

/* Converts src_len interleaved-float 48 kHz frames into 44.1 kHz frames written
   to out. Returns the number of output frames, or OPUS_BUFFER_TOO_SMALL when
   out_capacity cannot hold the whole block; in that case no state is updated
   and out is left untouched. */
int opus_r44100_process(OpusResampler44100 *st, const float *src, int src_len,
      float *out, int out_capacity);

#endif /* OPUS_RESAMPLER_44100_H */
