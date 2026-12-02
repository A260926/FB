/*
 * This file is part of libdcadec.
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by the
 * Free Software Foundation; either version 2.1 of the License, or (at your
 * option) any later version.
 *
 * This library is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License
 * for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this library; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#ifndef WAVEOUT_H
#define WAVEOUT_H

#include "dca_context.h"

/**@{*/
/** Write a mono WAV file for each native DTS channel */
#define DCADEC_WAVEOUT_FLAG_MONO    0x01

/** Clip instead of raising PCM overflow error */
#define DCADEC_WAVEOUT_FLAG_CLIP    0x02
/**@}*/

/**
 * Native DTS loudspeaker positions, in the order of the native speaker mask
 * bits. A speaker identity used by the splitting plan is the corresponding
 * bit mask, i.e. (1 << dcadec_speaker).
 */
enum dcadec_speaker {
    DCADEC_SPKR_C,    DCADEC_SPKR_L,    DCADEC_SPKR_R,    DCADEC_SPKR_Ls,
    DCADEC_SPKR_Rs,   DCADEC_SPKR_LFE1, DCADEC_SPKR_Cs,   DCADEC_SPKR_Lsr,
    DCADEC_SPKR_Rsr,  DCADEC_SPKR_Lss,  DCADEC_SPKR_Rss,  DCADEC_SPKR_Lc,
    DCADEC_SPKR_Rc,   DCADEC_SPKR_Lh,   DCADEC_SPKR_Ch,   DCADEC_SPKR_Rh,
    DCADEC_SPKR_LFE2, DCADEC_SPKR_Lw,   DCADEC_SPKR_Rw,   DCADEC_SPKR_Oh,
    DCADEC_SPKR_Lhs,  DCADEC_SPKR_Rhs,  DCADEC_SPKR_Chr,  DCADEC_SPKR_Lhr,
    DCADEC_SPKR_Rhr,  DCADEC_SPKR_Cl,   DCADEC_SPKR_Ll,   DCADEC_SPKR_Rl,
    DCADEC_SPKR_RSV1, DCADEC_SPKR_RSV2, DCADEC_SPKR_RSV3, DCADEC_SPKR_RSV4,

    DCADEC_SPKR_COUNT
};

/** Native DTS speaker bit mask, e.g. DCADEC_SPKR_BIT(DCADEC_SPKR_Ls).
 *  Shifted unsigned so the highest speaker position (bit 31) stays defined;
 *  it narrows to the same signed-int mask used by the rest of the API. */
#define DCADEC_SPKR_BIT(speaker)  ((int)(1u << (speaker)))

struct dcadec_waveout;

/**
 * Description of a single output file of a splitting plan.
 *
 * Each output declares the target channel mask written into its WAV header
 * and the native DTS speakers that feed its slots, ordered exactly as the
 * channels must appear interleaved in the target WAV file. The same native
 * speaker may be referenced by several outputs, but speaker identities must
 * not repeat within one output.
 */
struct dcadec_waveout_plan {
    /** Name of the output WAV file. Must be non-NULL; standard output is
     *  not supported for planned outputs. */
    const char *name;

    /** Target WAVEFORMATEXTENSIBLE channel mask written to the WAV header.
     *  Number of bits set to 1 must equal nslots. */
    int channel_mask;

    /** Number of interleaved slots in the target WAV file. */
    int nslots;

    /** Array of nslots native speaker bits (DCADEC_SPKR_BIT values), one per
     *  target WAV slot. The array is copied when the writer is opened. */
    const int *speakers;
};

/**
 * Open a splitting WAV writer.
 *
 * Unlike dcadec_waveout_open(), no files are created here: the plan is
 * validated and copied, and the output files are opened lazily on the first
 * successful dcadec_waveout_write() call. PCM passed to
 * dcadec_waveout_write() must use native DTS channel layout; the plane
 * ordering is derived on every call from the incoming native channel mask,
 * so planes may be added or reordered between calls without affecting the
 * mapping of speakers to output slots.
 *
 * @param plan      Array of ntracks output descriptions.
 * @param ntracks   Number of outputs. Must be between 1 and
 *                  DCADEC_SPKR_COUNT. Output file names must be unique.
 * @param flags     Any number of DCADEC_WAVEOUT_FLAG_* constants OR'ed
 *                  together. DCADEC_WAVEOUT_FLAG_MONO is ignored.
 *
 * @return      Writer handle on success, NULL when the plan is invalid.
 */
DCADEC_API struct dcadec_waveout *dcadec_waveout_open_plan(
    const struct dcadec_waveout_plan *plan, int ntracks, int flags);

/**
 * Index of the first output whose disk write failed, in the order of the
 * plan passed to dcadec_waveout_open_plan(). Once such a failure happens the
 * session is stopped: further writes are rejected without touching any
 * output, and the session is meant to be closed and discarded.
 *
 * @return      Zero-based failed track index, or -1 when no I/O failure
 *              happened (including writers opened without a plan).
 */
DCADEC_API int dcadec_waveout_failed_track(struct dcadec_waveout *wave);

/**
 * Write the block of PCM samples to WAV file. The first call to this function
 * writes the WAV header. Subsequent calls must have audio parameters identical
 * to the first call, excluding nsamples parameter which can change between
 * calls.
 *
 * @param wave    Writer handle.
 *
 * @param samples   Array of pointers to planes containing PCM data for active
 *                  channels. Normally, channels must be ordered according to
 *                  WAVEFORMATEXTENSIBLE specification. However, when
 *                  DCADEC_WAVEOUT_FLAG_MONO is set, or when the writer was
 *                  opened with dcadec_waveout_open_plan(), native DTS channel
 *                  layout should be provided.
 *
 * @param nsamples  Number of PCM samples in each plane.
 *
 * @param channel_mask  Bit mask indicating active channels. Number of bits set
 *                      to 1 indicates the total number of planes to write. For
 *                      planned writers this is the native source mask; it may
 *                      change between calls as long as every speaker required
 *                      by the plan stays present.
 *
 * @param sample_rate       Audio sample rate in Hz.
 *
 * @param bits_per_sample   Audio PCM resolution in bits.
 *
 * @return      0 on success, negative error code on failure. Positive return
 *              value indicates number of out-of-range PCM samples that were
 *              clipped. When a request is invalid, no output file contents or
 *              frame counts are modified.
 */
DCADEC_API int dcadec_waveout_write(struct dcadec_waveout *wave, int **samples,
                                    int nsamples, int channel_mask,
                                    int sample_rate, int bits_per_sample);
/**
 * Open WAV writer to file or standard output.
 *
 * @param name  Name of the file to be opened. Pass NULL to open standard
 *              output. When DCADEC_WAVEOUT_FLAG_MONO is set, name must be
 *              non-NULL and must include `%s' sub-string that will be replaced
 *              with DTS channel name.
 *
 * @param flags Any number of DCADEC_WAVEOUT_FLAG_* constants OR'ed together.
 *
 * @return      Writer handle on success, NULL on failure.
 */
DCADEC_API struct dcadec_waveout *dcadec_waveout_open(const char *name, int flags);

/**
 * Close WAV writer. This function updates the WAV header if possible.
 *
 * @param wave    Writer handle.
 */
DCADEC_API void dcadec_waveout_close(struct dcadec_waveout *wave);

#endif
