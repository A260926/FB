/* -*- c-basic-offset: 4 indent-tabs-mode: nil -*-  vi:set ts=8 sts=4 sw=4: */

/*
    Rubber Band Library
    An audio time-stretching and pitch-shifting library.
    Copyright 2007-2024 Particular Programs Ltd.

    This program is free software; you can redistribute it and/or
    modify it under the terms of the GNU General Public License as
    published by the Free Software Foundation; either version 2 of the
    License, or (at your option) any later version.  See the file
    COPYING included with this distribution for more information.

    Alternatively, if you have a valid commercial licence for the
    Rubber Band Library obtained by agreement with the copyright
    holders, you may redistribute and/or modify it under the terms
    described in that licence.

    If you wish to distribute code using the Rubber Band Library
    under terms other than those of the GNU General Public License,
    you must obtain a valid commercial licence before doing so.
*/

#ifndef RUBBERBAND_R2RENDERINDEX_H
#define RUBBERBAND_R2RENDERINDEX_H

#include <cstddef>
#include <map>
#include <memory>
#include <istream>
#include <ostream>

namespace RubberBand
{

/**
 * Offline partition render index for the R2 (Faster) engine.
 *
 * An R2RenderIndex is built once for a single source track by
 * analysing the whole of that track's audio.  The resulting index is
 * immutable and self-contained: it retains no pointers to the source
 * material, to the reader callback used during analysis, or to any
 * analysis object.  It can be saved to a stream, destroyed, reloaded
 * in another process, and shared between any number of worker
 * threads.
 *
 * Each worker can render any half-open interval of the stretched
 * output, in any order, repeatedly or in parallel, supplying the
 * source audio afresh through a ReadAt callback.  Concatenating the
 * rendered intervals yields PCM identical (to within floating point
 * rounding) to a single sequential R2Stretcher run over the same
 * source with the same key-frame curve and configuration.
 *
 * The supported configuration is fixed: the built-in FFT, the R2
 * engine, OptionThreadingNever, OptionPhaseIndependent,
 * OptionTransientsCrisp, the standard window, smoothing off,
 * pitchScale == 1, 48 kHz sample rate, one or two channels.
 */
class R2RenderIndex
{
public:
    /**
     * Callback type for reading source material.  The implementation
     * must write the \p count frames starting at absolute source
     * frame \p first into the planar buffers \p output (one pointer
     * per channel).  It never receives negative coordinates or
     * requests beyond the end of the source.  Return false on failure;
     * in that case the render fails and its destination buffers are
     * left untouched.
     */
    typedef bool (*ReadAt)(void *context,
                           size_t first,
                           size_t count,
                           float *const *output);

    /**
     * Analyse a complete track and build its render index.
     *
     * \p sampleRate must be 48000; \p channels must be 1 or 2.
     * \p inputFrames is the total source length.  \p timeRatio is the
     * overall time ratio; \p keyFrames maps absolute source frame
     * numbers to absolute output frame numbers, starting at (0,0) and
     * ending at the exact total input/output frame counts, strictly
     * increasing, with every segment slope in [0.5, 2].  \p stride is
     * the output-frame spacing of the sparse boundary states and must
     * be in [4096, 65536].
     *
     * The analysis pass may read the entire source through \p reader
     * but performs no inverse FFT and synthesises no PCM.  Returns a
     * null pointer if the arguments or the source data are invalid.
     */
    static std::shared_ptr<const R2RenderIndex>
    build(size_t sampleRate,
          size_t channels,
          size_t inputFrames,
          double timeRatio,
          size_t stride,
          const std::map<size_t, size_t> &keyFrames,
          ReadAt reader,
          void *readerContext);

    /**
     * Reload an index previously written with save().  The stream
     * must contain a complete, untruncated index produced by the same
     * build configuration.  Returns a null pointer on any mismatch,
     * contradiction or truncation.
     */
    static std::shared_ptr<const R2RenderIndex>
    load(std::istream &stream);

    virtual ~R2RenderIndex();

    /** Total number of source frames the index was built from. */
    size_t getInputFrames() const;

    /** Total number of stretched output frames, equal to the final
     *  key-frame output coordinate. */
    size_t getOutputFrames() const;

    /**
     * Write a self-contained binary representation of the index to
     * \p stream.  Throws std::runtime_error if the stream cannot be
     * written.  The index contains no callbacks, contexts, PCM or
     * object addresses.
     */
    void save(std::ostream &stream) const;

    /**
     * Render the half-open output interval [first, first + count).
     * On success exactly \p count frames are written per channel into
     * \p output.  A legal zero-length request succeeds without reading
     * any source or touching the buffers.  Out-of-range requests, null
     * callbacks or reader failures return false and leave the
     * destination buffers unchanged.
     *
     * The call is logically const and uses only stack/thread-local
     * working storage, so many threads may render through the same
     * index concurrently as long as each supplies its own reader
     * context and output buffers.
     */
    bool render(size_t first,
                size_t count,
                ReadAt reader,
                void *readerContext,
                float *const *output) const;

private:
    R2RenderIndex(const R2RenderIndex &) = delete;
    R2RenderIndex &operator=(const R2RenderIndex &) = delete;

    struct Data;
    explicit R2RenderIndex(std::shared_ptr<const Data> data);

    std::shared_ptr<const Data> m_d;
};

}

#endif
