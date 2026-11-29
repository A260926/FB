/**
 * \file mlt_conform.h
 * \brief same-clock frame rate and sample rate conforming producer
 *
 * Copyright (C) 2026 Meltytech, LLC
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#ifndef MLT_CONFORM_H
#define MLT_CONFORM_H

#include "mlt_export.h"
#include "mlt_producer.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Create a producer that re-times a plain source to an output clock.
 *
 * The returned producer can be inserted directly into a playlist or tractor.
 * It owns a copy of \p output_profile and holds a reference on \p source; the
 * caller may release its own reference as soon as this returns, and frames
 * handed out by the conform producer keep the source alive until they close.
 *
 * Only an unedited source is supported: no cut, in point 0, out point
 * length - 1, speed 1.0. The source profile supplies the material frame rate.
 * Audio is produced as interleaved 32-bit float PCM; output frame n pulls a
 * continuous, resampled sample window computed against the output clock while
 * video frame n shows source frame floor(n * source_fps / output_fps).
 *
 * No decoding happens at construction time: the source is only driven through
 * MLT's lazy frame callbacks when an image or audio is requested.
 *
 * \public \memberof mlt_producer_s
 * \param output_profile the profile describing the output clock
 * \param source the unedited source producer whose profile is the material clock
 * \param source_audio_rate the PCM sample rate delivered by the source, must be positive
 * \param output_audio_rate the PCM sample rate to produce, must be positive
 * \param channels the number of interleaved audio channels, must be positive
 * \return a new conform producer, or NULL when any argument or length is invalid
 */
MLT_EXPORT mlt_producer mlt_producer_conform(mlt_profile output_profile,
                                             mlt_producer source,
                                             int source_audio_rate,
                                             int output_audio_rate,
                                             int channels);

#ifdef __cplusplus
}
#endif

#endif
