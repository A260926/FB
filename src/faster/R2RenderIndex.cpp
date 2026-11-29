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

#include "rubberband/R2RenderIndex.h"

#include "src/common/FFT.h"
#include "src/common/Window.h"
#include "src/common/RingBuffer.h"
#include "src/common/StretchCalculator.h"
#include "CompoundAudioCurve.h"
#include "SilentAudioCurve.h"
#include "src/common/Allocators.h"
#include "src/common/VectorOps.h"
#include "src/common/VectorOpsComplex.h"
#include "src/common/mathmisc.h"
#include "src/common/Log.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace RubberBand
{

namespace
{

// Fixed configuration supported by the render index, matching the
// R2 (Faster) engine in offline mode at 48 kHz.
static const size_t FixedSampleRate = 48000;
static const size_t FixedFftSize    = 2048; // m_defaultFftSize
static const size_t FixedWindowSize = 2048; // smoothing off, standard
static const size_t DefaultIncrement = 256; // m_defaultIncrement
static const size_t FixedHalfWindow = FixedWindowSize / 2;
static const size_t RingCapacity    = FixedWindowSize * 2;
static const size_t BinCount        = FixedFftSize / 2 + 1;

static const uint32_t FormatMagic   = 0x52425249; // "RBRI"
static const uint32_t FormatVersion = 1;

Log
quietLog()
{
    auto noop0 = [](const char *) { };
    auto noop1 = [](const char *, double) { };
    auto noop2 = [](const char *, double, double) { };
    return Log(noop0, noop1, noop2);
}

// Faithful offline (non-realtime, no expected-duration shrink) port
// of R2Stretcher::calculateSizes for the fixed configuration.  For
// effective ratios in [0.5, 2] the FFT and window sizes remain 2048;
// only the input increment changes.
struct EngineSizes {
    size_t increment;
    size_t fftSize;
    size_t windowSize;
};

EngineSizes
calculateEngineSizes(double effectiveRatio, size_t expectedInputDuration)
{
    size_t inputIncrement = DefaultIncrement;
    size_t windowSize = FixedFftSize;
    size_t outputIncrement;
    const double r = effectiveRatio;

    if (r < 1.0) {
        inputIncrement = windowSize / 4;            // 512
        while (inputIncrement >= 512) inputIncrement /= 2; // -> 256
        outputIncrement = size_t(floor(inputIncrement * r));
        if (outputIncrement < 1) {
            outputIncrement = 1;
            inputIncrement = roundUp(lrint(ceil(outputIncrement / r)));
            windowSize = inputIncrement * 4;
        }
    } else {
        outputIncrement = windowSize / 6;           // 341
        inputIncrement = size_t(outputIncrement / r);
        while (outputIncrement > 1024 && inputIncrement > 1) {
            outputIncrement /= 2;
            inputIncrement = size_t(outputIncrement / r);
        }
        while (inputIncrement < 1) {
            outputIncrement *= 2;
            inputIncrement = size_t(outputIncrement / r);
        }
        windowSize = std::max(windowSize,
                              roundUp(outputIncrement * 6));
    }

    // R2 shrinks the hop for very short inputs.  Mirrored for parity.
    if (expectedInputDuration > 0) {
        while (inputIncrement * 4 > expectedInputDuration &&
               inputIncrement > 1) {
            inputIncrement /= 2;
        }
    }

    return {inputIncrement, windowSize, windowSize};
}

// Sparse entry state captured at an output-grid boundary.  Holds only
// per-channel spectral phase state and a few schedule scalars: no PCM,
// magnitudes, callbacks or object addresses.
struct Boundary
{
    uint32_t grid = 0;        // output-frame grid line this state serves
    uint32_t chunk = 0;       // first chunk processed from this state
    int64_t  rawOrigin = 0;   // raw output count at "chunk"

    // Per-channel engine scalars (R2 keeps these in each ChannelData).
    std::vector<float> unityResetLow;
    std::vector<uint8_t> unchanged;

    // Indexed [channel][bin].
    std::vector<std::vector<double> > prevPhase;
    std::vector<std::vector<double> > prevError;
    std::vector<std::vector<double> > unwrappedPhase;
};

// Source sample with the offline half-window zero prefill.  Out of
// range coordinates read as zero.
double
streamValue(const std::vector<std::vector<float> > &planar,
            size_t channel,
            long long sourceFrame)
{
    if (sourceFrame < 0) return 0.0;
    if (size_t(sourceFrame) >= planar[channel].size()) return 0.0;
    return double(planar[channel][size_t(sourceFrame)]);
}

// fftshift used by R2's cutShiftAndFold when window == fft size.
void
shiftHalves(const float *src, double *dst)
{
    const size_t hs = FixedHalfWindow;
    for (size_t i = 0; i < hs; ++i) dst[i] = double(src[hs + i]);
    for (size_t i = 0; i < hs; ++i) dst[hs + i] = double(src[i]);
}

void
unshiftHalves(const double *src, float *dst)
{
    const size_t hs = FixedHalfWindow;
    for (size_t i = 0; i < hs; ++i) dst[i] = float(src[hs + i]);
    for (size_t i = 0; i < hs; ++i) dst[hs + i] = float(src[i]);
}

// Exact re-creation of R2Stretcher::modifyChunk for the fixed
// configuration (OptionPhaseIndependent, TransientsCrisp, standard
// window, pitch scale 1).  On entry phase holds the unmodified
// analysis phases; prevPhase receives them bin by bin, exactly as R2
// does.  phase, prevError and unwrapped are updated in place.
void
applyModify(const std::vector<int32_t> &increments,
            size_t chunk,
            int phaseIncrement,
            size_t increment,
            double timeRatio,
            size_t sampleRate,
            float &unityResetLow,
            double *R__ phase,
            double *R__ prevPhase,
            double *R__ prevError,
            double *R__ unwrappedPhase,
            bool &unchanged)
{
    bool phaseReset = (increments[chunk] < 0) || (chunk == 0);

    const double rate = double(sampleRate);
    const int count = int(FixedFftSize / 2);
    bool unchangedNow = unchanged &&
        (size_t(phaseIncrement) == increment);
    bool fullReset = phaseReset;
    bool bandlimited = false;
    int bandlow = 0, bandhigh = count;

    const float r = float(timeRatio);
    if (fabsf(r - 1.f) < 1.e-6f) {
        if (!phaseReset) {
            // Unity ratio: R2 upgrades to a band-limited reset that
            // keeps the phase vocoder in the middle of the spectrum.
            phaseReset = true;
            bandlimited = true;
            bandlow = lrint((unityResetLow * FixedFftSize) / rate);
            bandhigh = count;
        }
        unityResetLow *= 0.9f;
    } else {
        unityResetLow = 16000.f;
    }

    // OptionPhaseIndependent means laminar == false, so the distance
    // /inheritance machinery and the frequency-limit distances have
    // no effect on the result; the loop still walks high bin to low.
    for (int i = count; i >= 0; --i) {
        bool resetThis = phaseReset;
        if (bandlimited) {
            if (resetThis && i > bandlow && i < bandhigh) {
                resetThis = false;
                fullReset = false;
            }
        }

        double p = phase[i];
        double perr = 0.0;
        double outphase = p;

        if (!resetThis) {
            double omega =
                (2.0 * M_PI * double(increment) * i)
                / double(FixedFftSize);
            double ep = prevPhase[i] + omega;
            perr = princarg(p - ep);
            double advance =
                double(phaseIncrement) * ((omega + perr)
                                          / double(increment));
            outphase = unwrappedPhase[i] + advance;
        }

        prevError[i] = perr;
        prevPhase[i] = p;
        phase[i] = outphase;
        unwrappedPhase[i] = outphase;
    }

    if (fullReset) unchangedNow = true;
    unchanged = unchangedNow;
}

} // namespace

struct R2RenderIndex::Data
{
    size_t sampleRate = 0;
    size_t channels = 0;
    size_t inputFrames = 0;
    size_t outputFrames = 0;
    size_t stride = 0;
    size_t increment = DefaultIncrement;
    double timeRatio = 1.0;

    // Complete hop schedule: signed phase increments, one per chunk.
    std::vector<int32_t> increments;

    // Sparse boundary states in increasing grid/chunk order.
    std::vector<Boundary> boundaries;
};

R2RenderIndex::R2RenderIndex(std::shared_ptr<const Data> data) :
    m_d(std::move(data))
{
}

R2RenderIndex::~R2RenderIndex() = default;

size_t
R2RenderIndex::getInputFrames() const
{
    return m_d->inputFrames;
}

size_t
R2RenderIndex::getOutputFrames() const
{
    return m_d->outputFrames;
}

static bool
validateKeyFrames(size_t inputFrames,
                  double timeRatio,
                  const std::map<size_t, size_t> &keyFrames,
                  size_t &outputFramesOut)
{
    if (keyFrames.empty()) return false;
    if (keyFrames.begin()->first != 0 || keyFrames.begin()->second != 0) {
        return false;
    }

    const size_t expectedEnd = llround(double(inputFrames) * timeRatio);

    size_t prevIn = 0, prevOut = 0;
    size_t index = 0;
    bool sawEnd = false;

    for (auto kv : keyFrames) {
        size_t in = kv.first;
        size_t out = kv.second;

        if (in > inputFrames) return false;

        if (index > 0) {
            if (in <= prevIn || out <= prevOut) return false;
            double slope = double(out - prevOut) / double(in - prevIn);
            if (!(slope >= 0.5 && slope <= 2.0)) return false;
        }

        if (index + 1 == keyFrames.size()) {
            if (in != inputFrames || out != expectedEnd) return false;
            outputFramesOut = out;
            sawEnd = true;
        }

        prevIn = in;
        prevOut = out;
        ++index;
    }

    return sawEnd;
}

std::shared_ptr<const R2RenderIndex>
R2RenderIndex::build(size_t sampleRate,
                     size_t channels,
                     size_t inputFrames,
                     double timeRatio,
                     size_t stride,
                     const std::map<size_t, size_t> &keyFrames,
                     ReadAt reader,
                     void *readerContext)
{
    if (sampleRate != FixedSampleRate) return nullptr;
    if (channels != 1 && channels != 2) return nullptr;
    if (inputFrames == 0) return nullptr;
    if (!std::isfinite(timeRatio) || timeRatio <= 0.0) return nullptr;
    if (stride < 4096 || stride > 65536) return nullptr;
    if (!reader) return nullptr;

    size_t outputFrames = 0;
    if (!validateKeyFrames(inputFrames, timeRatio, keyFrames, outputFrames)) {
        return nullptr;
    }

    // R2 derives the analysis hop from the effective ratio (which
    // equals timeRatio at pitch scale 1).  The window/FFT stay at
    // 2048 throughout the supported [0.5, 2] ratio range.
    EngineSizes sizes = calculateEngineSizes(timeRatio, inputFrames);
    const size_t increment = sizes.increment;
    if (sizes.fftSize != FixedFftSize ||
        sizes.windowSize != FixedWindowSize || increment == 0) {
        return nullptr;
    }

    // Read the whole source once through the caller's reader.  The PCM
    // lives only for this analysis call and is never stored.
    std::vector<std::vector<float> > planar(channels);
    {
        std::vector<float *> planes(channels);
        for (size_t c = 0; c < channels; ++c) {
            planar[c].resize(inputFrames);
            planes[c] = planar[c].data();
        }
        if (!reader(readerContext, 0, inputFrames, planes.data())) {
            return nullptr;
        }
    }

    Log log = quietLog();

    // ----------------------------------------------------------------
    // Study pass (forward FFTs only).  Mirrors R2Stretcher::study():
    // half-window zero prefill, mono mixdown ring fed incrementally,
    // Hann-windowed forward magnitudes feeding the onset and silence
    // curves.  No inverse transform is ever performed.
    // ----------------------------------------------------------------
    std::vector<float> mix(inputFrames, 0.f);
    for (size_t i = 0; i < inputFrames; ++i) {
        float sum = 0.f;
        for (size_t c = 0; c < channels; ++c) sum += planar[c][i];
        mix[i] = sum / float(channels);
    }

    RingBuffer<float> inbuf(RingCapacity);
    inbuf.zero(int(FixedHalfWindow));

    FFT studyFft(FixedFftSize);
    studyFft.initDouble();
    Window<float> analysisWindow(HannWindow, FixedWindowSize);
    CompoundAudioCurve::Parameters curveParams{int(sampleRate),
                                                int(FixedFftSize)};
    CompoundAudioCurve phaseResetCurve(curveParams);
    phaseResetCurve.setType(CompoundAudioCurve::CompoundDetector);
    SilentAudioCurve silentCurve(curveParams);

    std::vector<float> phaseResetDf;
    std::vector<bool> silence;
    std::vector<float> fltWork(FixedWindowSize, 0.f);
    std::vector<float> magFloat(BinCount, 0.f);

    size_t consumed = 0;
    size_t inputDuration = 0;

    auto studyOne = [&]() {
        size_t ready = size_t(inbuf.getReadSpace());
        inbuf.peek(fltWork.data(),
                   int(std::min(ready, FixedWindowSize)));

        // R2 study with aWindowSize == fftSize applies only the
        // in-place Hann cut (no fftshift), then a float forward
        // magnitude FFT.  The built-in FFT promotes to double
        // internally, matching R2Stretcher::study() exactly.
        analysisWindow.cut(fltWork.data());
        studyFft.forwardMagnitude(fltWork.data(), magFloat.data());

        phaseResetDf.push_back
            (phaseResetCurve.processFloat(magFloat.data(),
                                           int(increment)));
        silence.push_back
            (silentCurve.processFloat(magFloat.data(),
                                       int(increment)) > 0.f);

        inputDuration += increment;
        inbuf.skip(int(increment));
    };

    // Single interleaved feed/analyse loop, identical to
    // R2Stretcher::study() called once with final == true: full
    // windows while data is plentiful, sub-window tail at the end.
    const bool final = true;
    while (consumed < inputFrames) {
        int writeSpace = inbuf.getWriteSpace();
        size_t writable =
            std::min(size_t(writeSpace), inputFrames - consumed);

        if (writable > 0) {
            inbuf.write(mix.data() + consumed, int(writable));
            consumed += writable;
        }

        while ((inbuf.getReadSpace() >= int(FixedWindowSize)) ||
               (final && (inbuf.getReadSpace() >= int(FixedHalfWindow)))) {
            studyOne();
        }
    }

    inputDuration += size_t(inbuf.getReadSpace());
    if (inputDuration > FixedHalfWindow) inputDuration -= FixedHalfWindow;

    if (inputDuration != inputFrames) return nullptr;
    const size_t chunkCount = phaseResetDf.size();
    if (chunkCount == 0) return nullptr;

    // ----------------------------------------------------------------
    // Hop schedule: StretchCalculator over the key-frame curve, then
    // the same silence-driven phase reset rule as R2Stretcher.
    // ----------------------------------------------------------------
    StretchCalculator calculator(sampleRate, increment,
                                 true /* hard peaks, TransientsCrisp */,
                                 log);
    calculator.setKeyFrameMap(keyFrames);
    std::vector<int> increments =
        calculator.calculate(timeRatio, inputDuration, phaseResetDf);

    {
        int history = 0;
        for (size_t i = 0; i < increments.size(); ++i) {
            if (i >= silence.size()) break;
            if (silence[i]) ++history;
            else history = 0;
            if (history >= int(FixedWindowSize / increment) &&
                increments[i] >= 0) {
                increments[i] = -increments[i];
            }
        }
    }

    if (increments.size() != chunkCount) return nullptr;
    for (int v : increments) {
        if (v == 0 || std::abs(v) >= int(FixedWindowSize)) return nullptr;
    }

    auto data = std::make_shared<Data>();
    data->sampleRate = sampleRate;
    data->channels = channels;
    data->inputFrames = inputFrames;
    data->outputFrames = outputFrames;
    data->stride = stride;
    data->timeRatio = timeRatio;
    data->increment = increment;
    data->increments.reserve(chunkCount);
    for (int v : increments) data->increments.push_back(int32_t(v));

    // Raw (pre-startSkip) output origin of each chunk from the schedule.
    std::vector<int64_t> rawOrigin(chunkCount + 1, 0);
    for (size_t j = 0; j < chunkCount; ++j) {
        int shift = (j + 1 < chunkCount) ? increments[j + 1] : increments[j];
        if (shift < 0) shift = -shift;
        rawOrigin[j + 1] = rawOrigin[j] + shift;
    }

    // ----------------------------------------------------------------
    // Boundary placement.  Grid line G (valid output frames) is served
    // by the latest chunk whose raw origin ends a full window before
    // G's raw position.  Then no earlier chunk can contribute to any
    // sample at or after G, so re-running from the boundary with an
    // empty accumulator reproduces every overlap contribution needed
    // for requests starting at >= G.
    // ----------------------------------------------------------------
    auto chunkForGrid = [&](size_t grid) -> size_t {
        int64_t limit = int64_t(grid) + int64_t(FixedHalfWindow)
            - int64_t(FixedWindowSize);
        size_t chosen = 0;
        for (size_t j = 0; j < chunkCount; ++j) {
            if (rawOrigin[j] <= limit) chosen = j;
            else break;
        }
        return chosen;
    };

    // A boundary must sit on a full-window chunk.  Sub-window chunks
    // exist only at the source tail and rely on a persistent fltbuf; a
    // render starting fresh cannot reproduce that stale tail, so never
    // anchor a boundary there.  The final grid that would land on such
    // a chunk is simply omitted (earlier boundaries still cover it).
    const size_t totalAvailable = FixedHalfWindow + inputFrames;
    auto isFullWindowChunk = [&](size_t j) -> bool {
        size_t used = j * increment;
        size_t rs = (totalAvailable > used)
            ? (totalAvailable - used) : 0;
        return rs >= FixedWindowSize;
    };

    for (size_t grid = 0; grid < outputFrames; grid += stride) {
        size_t j0 = chunkForGrid(grid);
        if (!isFullWindowChunk(j0)) continue;
        if (!data->boundaries.empty() &&
            data->boundaries.back().chunk == uint32_t(j0)) {
            continue; // short tracks may collapse adjacent grid lines
        }
        Boundary b;
        b.grid = uint32_t(grid);
        b.chunk = uint32_t(j0);
        b.rawOrigin = rawOrigin[j0];
        b.unityResetLow.assign(channels, 16000.f);
        b.unchanged.assign(channels, 1);
        b.prevPhase.resize(channels);
        b.prevError.resize(channels);
        b.unwrappedPhase.resize(channels);
        data->boundaries.push_back(std::move(b));
    }
    if (data->boundaries.empty()) return nullptr;

    // ----------------------------------------------------------------
    // Per-channel forward-only phase sweep.  Reproduces
    // analyseChunk() + modifyChunk() state evolution (no inverse FFT,
    // no synthesis) and snapshots spectral state at boundaries.
    // ----------------------------------------------------------------
    FFT fft(FixedFftSize);
    fft.initDouble();

    // Unread source (including the half-window prefill) before chunk j,
    // matching R2's process ring, so sub-window tail chunks overwrite
    // only the available prefix of the persistent fltbuf.
    auto readSpaceAt = [&](size_t j) -> size_t {
        size_t used = j * increment;
        return (totalAvailable > used) ? (totalAvailable - used) : 0;
    };

    for (size_t c = 0; c < channels; ++c) {
        std::vector<double> prevPhase(BinCount, 0.0);
        std::vector<double> prevError(BinCount, 0.0);
        std::vector<double> unwrapped(BinCount, 0.0);
        std::vector<double> phase(BinCount, 0.0);
        std::vector<double> magP(BinCount, 0.0);
        std::vector<float>  fltbuf(FixedWindowSize, 0.f);
        std::vector<double> dblbuf(FixedWindowSize, 0.0);
        bool unchanged = true;
        float unityResetLow = 16000.f;
        size_t nextBoundary = 0;

        for (size_t j = 0; j < chunkCount; ++j) {
            if (nextBoundary < data->boundaries.size() &&
                data->boundaries[nextBoundary].chunk == j) {
                Boundary &b = data->boundaries[nextBoundary];
                b.prevPhase[c] = prevPhase;
                b.prevError[c] = prevError;
                b.unwrappedPhase[c] = unwrapped;
                b.unityResetLow[c] = unityResetLow;
                b.unchanged[c] = uint8_t(unchanged ? 1 : 0);
                ++nextBoundary;
            }

            int phaseIncrement = data->increments[j];
            if (phaseIncrement < 0) phaseIncrement = -phaseIncrement;

            // analyseChunk, same buffer conventions as R2: float time
            // signal, Hann cut, half-window swap into the double FFT
            // buffer, forward polar transform.  Sub-window tail chunks
            // overwrite only the available prefix; fltbuf persists.
            size_t rs = readSpaceAt(j);
            size_t n = std::min(rs, FixedWindowSize);
            long long centre = (long long)j * (long long)increment;
            for (size_t i = 0; i < n; ++i) {
                fltbuf[i] = float(streamValue(planar, c,
                    centre - (long long)FixedHalfWindow + (long long)i));
            }
            analysisWindow.cut(fltbuf.data());
            shiftHalves(fltbuf.data(), dblbuf.data());
            fft.forwardPolar(dblbuf.data(), magP.data(), phase.data());

            applyModify(data->increments, j, phaseIncrement,
                        increment, timeRatio, sampleRate, unityResetLow,
                        phase.data(), prevPhase.data(),
                        prevError.data(), unwrapped.data(), unchanged);
        }

        if (nextBoundary != data->boundaries.size()) return nullptr;
    }

    std::shared_ptr<R2RenderIndex> index(new R2RenderIndex(data));
    return std::static_pointer_cast<const R2RenderIndex>(index);
}

// --------------------------------------------------------------------
// Rendering
// --------------------------------------------------------------------

namespace
{

struct ChannelRender
{
    std::vector<double> prevPhase;
    std::vector<double> prevError;
    std::vector<double> unwrapped;
    std::vector<double> phase;
    std::vector<double> mag;
    std::vector<double> dblbuf;
    std::vector<float>  fltbuf;
    std::vector<float>  accumulator;
    std::vector<float>  windowAccumulator;
    size_t fill = 0;
    bool unchanged = true;
    float unityResetLow = 16000.f;
};

} // namespace

bool
R2RenderIndex::render(size_t first,
                      size_t count,
                      ReadAt reader,
                      void *readerContext,
                      float *const *output) const
{
    if (first > m_d->outputFrames) return false;
    if (count > m_d->outputFrames - first) return false;
    if (!reader || !output) return false;
    for (size_t c = 0; c < m_d->channels; ++c) {
        if (!output[c]) return false;
    }
    if (count == 0) return true; // no reads, no writes

    const size_t channels = m_d->channels;
    const size_t chunkCount = m_d->increments.size();
    const size_t increment = m_d->increment;
    const int64_t startSkip = int64_t(FixedHalfWindow);
    const int64_t rawFirst = int64_t(first) + startSkip;
    const int64_t rawEnd = rawFirst + int64_t(count);
    const bool toTail = (first + count == m_d->outputFrames);

    // Latest boundary whose grid line is not after the request start.
    const Boundary *boundary = &m_d->boundaries[0];
    for (const Boundary &b : m_d->boundaries) {
        if (size_t(b.grid) <= first) boundary = &b;
        else break;
    }
    const size_t j0 = boundary->chunk;

    auto shiftOf = [&](size_t j) -> int {
        int s = (j + 1 < chunkCount) ? m_d->increments[j + 1]
                                     : m_d->increments[j];
        return s < 0 ? -s : s;
    };

    // Last scheduled chunk needed: every chunk whose synthesis window
    // can reach a requested raw position.  A tail request drains the
    // whole residual, so it always runs through the final chunk.
    size_t jLast;
    if (toTail) {
        jLast = chunkCount - 1;
    } else {
        jLast = j0;
        int64_t r = 0;
        for (size_t j = j0; j < chunkCount; ++j) {
            int64_t origin = boundary->rawOrigin + r;
            if (origin >= rawEnd) break;
            jLast = j;
            r += shiftOf(j);
        }
    }

    // ----------------------------------------------------------------
    // Bring the required source span in with a single reader call.
    // Chunk j's window covers source [j*increment - W/2,
    // j*increment + W/2); the union over consecutive chunks is one
    // contiguous, clamped interval.
    // ----------------------------------------------------------------
    long long srcLo = (long long)j0 * (long long)increment
        - (long long)FixedHalfWindow;
    long long srcHi = (long long)jLast * (long long)increment
        + (long long)FixedHalfWindow;
    srcLo = std::max(srcLo, 0LL);
    srcHi = std::min(srcHi, (long long)m_d->inputFrames);
    if (srcHi < srcLo) srcHi = srcLo;

    const size_t span = size_t(srcHi - srcLo);
    std::vector<std::vector<float> > local(channels);
    {
        std::vector<float *> planes(channels);
        for (size_t c = 0; c < channels; ++c) {
            local[c].resize(span);
            planes[c] = local[c].data();
        }
        if (span > 0 &&
            !reader(readerContext, size_t(srcLo), span, planes.data())) {
            return false; // destination untouched
        }
    }

    auto sampleAt = [&](size_t c, long long sourceFrame) -> double {
        if (sourceFrame < 0 ||
            size_t(sourceFrame) >= m_d->inputFrames) return 0.0;
        return double(local[c][size_t(sourceFrame - srcLo)]);
    };

    // Capture buffer indexed by raw position relative to the boundary
    // chunk's raw origin.  Skipped (startSkip) and trimmed (tail)
    // samples occupy slots that are simply never copied out.
    const int64_t synthRawOrigin = boundary->rawOrigin;
    const size_t captureSpan =
        size_t(rawEnd - synthRawOrigin) + FixedWindowSize + increment;

    std::vector<std::vector<float> > captured(channels);
    for (size_t c = 0; c < channels; ++c) {
        captured[c].assign(captureSpan, 0.f);
    }

    std::vector<ChannelRender> cr(channels);
    for (size_t c = 0; c < channels; ++c) {
        cr[c].prevPhase = boundary->prevPhase[c];
        cr[c].prevError = boundary->prevError[c];
        cr[c].unwrapped = boundary->unwrappedPhase[c];
        cr[c].phase.assign(BinCount, 0.0);
        cr[c].mag.assign(BinCount, 0.0);
        cr[c].dblbuf.assign(FixedWindowSize, 0.0);
        cr[c].fltbuf.assign(FixedWindowSize, 0.f);
        cr[c].accumulator.assign(FixedWindowSize * 2, 0.f);
        cr[c].windowAccumulator.assign(FixedWindowSize * 2, 0.f);
        cr[c].windowAccumulator[0] = 1.f; // match ChannelData guard
        cr[c].fill = 0;
        cr[c].unchanged = boundary->unchanged[c] != 0;
        cr[c].unityResetLow = boundary->unityResetLow[c];
    }

    FFT fft(FixedFftSize);
    fft.initDouble();
    Window<float> window(HannWindow, FixedWindowSize);
    const float windowAreaTimes1_5 = window.getArea() * 1.5f;
    const int64_t theoreticalEnd =
        startSkip + int64_t(m_d->outputFrames);

    // ----------------------------------------------------------------
    // Replicate R2's input-ring control flow.  Offline R2 interleaves
    // feeding and draining so the (capacity 2W+1) ring never has to
    // hold the whole source at once; a full window is always available
    // while source remains.  The number of unread frames before chunk
    // k is therefore just the linear count of prefilled plus source
    // samples minus the k hops already skipped.
    // ----------------------------------------------------------------
    const size_t totalWritten = FixedHalfWindow + m_d->inputFrames;
    auto readSpaceAt = [&](size_t k) -> size_t {
        size_t used = k * increment;
        return (totalWritten > used) ? (totalWritten - used) : 0;
    };

    int lastIncr = m_d->increments[chunkCount - 1];
    if (lastIncr < 0) lastIncr = -lastIncr;

    struct Action {
        bool drain;
        size_t chunk;   // valid when !drain
        int shift;
    };
    std::vector<Action> actions;
    {
        bool draining = false;
        size_t k = j0;
        size_t simFill = 0;
        int64_t rawPos = synthRawOrigin;

        while (true) {
            if (!draining) {
                size_t rs = readSpaceAt(k);
                if (rs < FixedWindowSize) {
                    if (rs == 0) break;            // ring empty: stop
                    if (rs < FixedHalfWindow) draining = true;
                }
            }

            if (!draining) {
                int shift = shiftOf(k);
                actions.push_back({false, k, shift});
                simFill = std::max(simFill, FixedWindowSize);
                simFill = (size_t(shift) < simFill)
                    ? simFill - size_t(shift) : 0;
                rawPos += shift;
                ++k;
                if (!toTail && rawPos >= rawEnd) break;
                continue;
            }

            // Draining: shift the residual accumulator out, trimming
            // the final write to the remaining fill, exactly as R2.
            if (simFill == 0) break;
            int shift = std::min(int(lastIncr), int(simFill));
            bool last = (simFill <= size_t(lastIncr));
            actions.push_back({true, 0, shift});
            simFill -= size_t(shift);
            rawPos += shift;
            if (last) break;
        }
    }

    std::vector<int64_t> rawOut(channels, synthRawOrigin);

    auto analyseModifySynthesise = [&](size_t c, size_t j) {
        ChannelRender &s = cr[c];

        // analyseChunk.  R2 peeks min(readSpace, W) samples into a
        // persistent fltbuf, so a sub-window tail chunk leaves the
        // unread tail holding the previous chunk's data rather than
        // zeroes.  Replicate by overwriting only the available prefix.
        size_t rs = readSpaceAt(j);
        size_t n = std::min(rs, FixedWindowSize);
        long long centre = (long long)j * (long long)increment;
        for (size_t i = 0; i < n; ++i) {
            s.fltbuf[i] = float(sampleAt(
                c, centre - (long long)FixedHalfWindow + (long long)i));
        }
        window.cut(s.fltbuf.data());
        shiftHalves(s.fltbuf.data(), s.dblbuf.data());
        fft.forwardPolar(s.dblbuf.data(), s.mag.data(), s.phase.data());

        int phaseIncrement = m_d->increments[j];
        if (phaseIncrement < 0) phaseIncrement = -phaseIncrement;

        applyModify(m_d->increments, j, phaseIncrement,
                    increment, m_d->timeRatio, m_d->sampleRate,
                    s.unityResetLow,
                    s.phase.data(), s.prevPhase.data(),
                    s.prevError.data(), s.unwrapped.data(), s.unchanged);

        // synthesiseChunk, honouring R2's unchanged shortcut.
        if (!s.unchanged) {
            const float factor = 1.f / float(FixedFftSize);
            for (size_t i = 0; i < BinCount; ++i) s.mag[i] *= factor;
            fft.inversePolar(s.mag.data(), s.phase.data(), s.dblbuf.data());
            unshiftHalves(s.dblbuf.data(), s.fltbuf.data());
        }
        window.cut(s.fltbuf.data());
        for (size_t i = 0; i < FixedWindowSize; ++i) {
            s.accumulator[i] += s.fltbuf[i];
        }
        s.fill = std::max(s.fill, FixedWindowSize);
        window.add(s.windowAccumulator.data(), windowAreaTimes1_5);
    };

    // writeChunk for one channel: normalise the outgoing shift, store
    // at raw positions (trimming beyond the theoretical end), then move
    // both accumulators down by the shift, exactly as R2Stretcher.
    auto writeShift = [&](size_t c, int si) {
        ChannelRender &s = cr[c];
        for (int i = 0; i < si; ++i) {
            s.accumulator[i] /= s.windowAccumulator[i];
        }

        size_t qty = size_t(si);
        if (rawOut[c] + int64_t(qty) > theoreticalEnd) {
            qty = size_t(std::max<int64_t>(
                0, theoreticalEnd - rawOut[c]));
        }
        for (size_t i = 0; i < qty; ++i) {
            int64_t idx = rawOut[c] + int64_t(i) - synthRawOrigin;
            if (idx >= 0 && size_t(idx) < captureSpan) {
                captured[c][size_t(idx)] = s.accumulator[i];
            }
        }
        rawOut[c] += si;

        const size_t effFill = s.fill;
        if (size_t(si) < effFill) {
            std::memmove(s.accumulator.data(),
                         s.accumulator.data() + si,
                         (effFill - si) * sizeof(float));
            std::memmove(s.windowAccumulator.data(),
                         s.windowAccumulator.data() + si,
                         (effFill - si) * sizeof(float));
            for (size_t i = effFill - si; i < effFill; ++i) {
                s.accumulator[i] = 0.f;
                s.windowAccumulator[i] = 0.f;
            }
            s.fill = effFill - size_t(si);
        } else {
            std::fill(s.accumulator.begin(),
                      s.accumulator.begin() + effFill, 0.f);
            std::fill(s.windowAccumulator.begin(),
                      s.windowAccumulator.begin() + effFill, 0.f);
            s.fill = 0;
        }
    };

    for (const Action &a : actions) {
        if (!a.drain) {
            for (size_t c = 0; c < channels; ++c) {
                analyseModifySynthesise(c, a.chunk);
            }
        }
        for (size_t c = 0; c < channels; ++c) {
            writeShift(c, a.shift);
        }
    }

    // All synthesis succeeded: only now touch the caller's buffers.
    for (size_t c = 0; c < channels; ++c) {
        int64_t base = rawFirst - synthRawOrigin;
        for (size_t i = 0; i < count; ++i) {
            output[c][i] = captured[c][size_t(base + int64_t(i))];
        }
    }

    return true;
}

// --------------------------------------------------------------------
// Binary serialization
// --------------------------------------------------------------------

namespace
{

class Writer
{
public:
    explicit Writer(std::ostream &s) : m_s(s) { }

    void u8(uint8_t v) { raw(&v, 1); }
    void u32(uint32_t v) {
        uint8_t b[4] = {
            uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16),
            uint8_t(v >> 24)
        };
        raw(b, 4);
    }
    void u64(uint64_t v) {
        uint8_t b[8];
        for (int i = 0; i < 8; ++i) b[i] = uint8_t(v >> (8 * i));
        raw(b, 8);
    }
    void i64(int64_t v) { u64(uint64_t(v)); }
    void f32(float v) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        u32(bits);
    }
    void f64(double v) {
        uint64_t bits;
        std::memcpy(&bits, &v, 8);
        u64(bits);
    }
    void raw(const void *p, size_t n) {
        m_s.write(static_cast<const char *>(p), std::streamsize(n));
        if (!m_s) throw std::runtime_error("R2RenderIndex: write failed");
    }
private:
    std::ostream &m_s;
};

class Reader
{
public:
    explicit Reader(std::istream &s) : m_s(s), m_ok(true) { }

    bool ok() const { return m_ok; }

    uint8_t u8() {
        uint8_t v = 0;
        raw(&v, 1);
        return v;
    }
    uint32_t u32() {
        uint8_t b[4] = {0, 0, 0, 0};
        raw(b, 4);
        return uint32_t(b[0]) | (uint32_t(b[1]) << 8) |
               (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
    }
    uint64_t u64() {
        uint8_t b[8];
        raw(b, 8);
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= uint64_t(b[i]) << (8 * i);
        return v;
    }
    int64_t i64() { return int64_t(u64()); }
    float f32() {
        uint32_t bits = u32();
        float v;
        std::memcpy(&v, &bits, 4);
        return v;
    }
    double f64() {
        uint64_t bits = u64();
        double v;
        std::memcpy(&v, &bits, 8);
        return v;
    }
    void raw(void *p, size_t n) {
        if (m_ok) {
            m_s.read(static_cast<char *>(p), std::streamsize(n));
            if (m_s.gcount() != std::streamsize(n)) m_ok = false;
        }
    }
private:
    std::istream &m_s;
    bool m_ok;
};

} // namespace

void
R2RenderIndex::save(std::ostream &stream) const
{
    const Data &d = *m_d;
    Writer w(stream);

    w.u32(FormatMagic);
    w.u32(FormatVersion);
    w.u64(d.sampleRate);
    w.u64(d.channels);
    w.u64(d.inputFrames);
    w.u64(d.outputFrames);
    w.u64(d.stride);
    w.u64(d.increment);
    w.f64(d.timeRatio);

    w.u64(d.increments.size());
    for (int32_t v : d.increments) w.u32(uint32_t(v));

    w.u64(d.boundaries.size());
    for (const Boundary &b : d.boundaries) {
        w.u32(b.grid);
        w.u32(b.chunk);
        w.i64(b.rawOrigin);
        for (size_t c = 0; c < d.channels; ++c) {
            w.f32(b.unityResetLow[c]);
            w.u8(b.unchanged[c]);
            w.raw(b.prevPhase[c].data(), BinCount * sizeof(double));
            w.raw(b.prevError[c].data(), BinCount * sizeof(double));
            w.raw(b.unwrappedPhase[c].data(), BinCount * sizeof(double));
        }
    }

    stream.flush();
    if (!stream) throw std::runtime_error("R2RenderIndex: save failed");
}

std::shared_ptr<const R2RenderIndex>
R2RenderIndex::load(std::istream &stream)
{
    Reader r(stream);

    const uint32_t magic = r.u32();
    const uint32_t version = r.u32();
    if (!r.ok() || magic != FormatMagic || version != FormatVersion) {
        return nullptr;
    }

    auto data = std::make_shared<Data>();
    data->sampleRate = r.u64();
    data->channels = r.u64();
    data->inputFrames = r.u64();
    data->outputFrames = r.u64();
    data->stride = r.u64();
    data->increment = r.u64();
    data->timeRatio = r.f64();

    if (!r.ok()) return nullptr;

    if (data->sampleRate != FixedSampleRate) return nullptr;
    if (data->channels != 1 && data->channels != 2) return nullptr;
    if (data->inputFrames == 0 || data->outputFrames == 0) return nullptr;
    if (data->stride < 4096 || data->stride > 65536) return nullptr;
    if (data->increment == 0 || data->increment > FixedWindowSize) {
        return nullptr;
    }
    if (!std::isfinite(data->timeRatio) || data->timeRatio <= 0.0) {
        return nullptr;
    }
    const size_t expectedEnd =
        llround(double(data->inputFrames) * data->timeRatio);
    if (expectedEnd != data->outputFrames) return nullptr;

    const uint64_t incCount = r.u64();
    if (!r.ok() || incCount == 0 ||
        incCount > uint64_t(data->inputFrames / data->increment + 4)) {
        return nullptr;
    }
    data->increments.resize(size_t(incCount));
    for (uint64_t i = 0; i < incCount; ++i) {
        data->increments[size_t(i)] = int32_t(r.u32());
    }
    for (int32_t v : data->increments) {
        if (v == 0 || std::abs(v) >= int(FixedWindowSize)) return nullptr;
    }

    const uint64_t bcount = r.u64();
    if (!r.ok() || bcount == 0) return nullptr;
    if (bcount > data->outputFrames / data->stride + 2) return nullptr;

    data->boundaries.resize(size_t(bcount));
    uint32_t prevGrid = 0;
    uint32_t prevChunk = 0;
    int64_t prevRaw = -1;
    for (uint64_t bi = 0; bi < bcount; ++bi) {
        Boundary &b = data->boundaries[size_t(bi)];
        b.grid = r.u32();
        b.chunk = r.u32();
        b.rawOrigin = r.i64();
        b.unityResetLow.resize(data->channels);
        b.unchanged.resize(data->channels);
        b.prevPhase.resize(data->channels);
        b.prevError.resize(data->channels);
        b.unwrappedPhase.resize(data->channels);
        for (size_t c = 0; c < data->channels; ++c) {
            b.unityResetLow[c] = r.f32();
            b.unchanged[c] = r.u8();
            b.prevPhase[c].resize(BinCount);
            b.prevError[c].resize(BinCount);
            b.unwrappedPhase[c].resize(BinCount);
            r.raw(b.prevPhase[c].data(), BinCount * sizeof(double));
            r.raw(b.prevError[c].data(), BinCount * sizeof(double));
            r.raw(b.unwrappedPhase[c].data(), BinCount * sizeof(double));
        }
        if (!r.ok()) return nullptr;
        if (b.chunk >= incCount) return nullptr;
        if (b.rawOrigin < 0) return nullptr;
        for (size_t c = 0; c < data->channels; ++c) {
            if (b.unchanged[c] > 1) return nullptr;
            if (!std::isfinite(b.unityResetLow[c])) return nullptr;
        }
        if (bi == 0) {
            if (b.grid != 0 || b.chunk != 0 || b.rawOrigin != 0) {
                return nullptr;
            }
        } else if (b.grid <= prevGrid || b.chunk <= prevChunk ||
                   b.rawOrigin <= prevRaw) {
            return nullptr;
        }
        prevGrid = b.grid;
        prevChunk = b.chunk;
        prevRaw = b.rawOrigin;
    }

    // Reject trailing bytes as well as truncation.
    char extra;
    if (stream.get(extra)) return nullptr;
    if (!stream.eof()) return nullptr;
    if (!r.ok()) return nullptr;

    std::shared_ptr<R2RenderIndex> index(new R2RenderIndex(data));
    return std::static_pointer_cast<const R2RenderIndex>(index);
}

} // namespace RubberBand
