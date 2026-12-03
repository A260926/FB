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

#include "StretchCalculator.h"

#include <math.h>
#include <iostream>
#include <deque>
#include <set>
#include <cassert>
#include <algorithm>
#include <sstream>

#include "sysutils.h"

namespace RubberBand
{
	
StretchCalculator::StretchCalculator(size_t sampleRate,
                                     size_t inputIncrement,
                                     bool useHardPeaks,
                                     Log log) :
    m_sampleRate(sampleRate),
    m_increment(inputIncrement),
    m_prevDf(0),
    m_prevRatio(1.0),
    m_prevTimeRatio(1.0),
    m_justReset(true),
    m_transientAmnesty(0),
    m_debugLevel(0),
    m_useHardPeaks(useHardPeaks),
    m_inFrameCounter(0),
    m_frameCheckpoint(0, 0),
    m_outFrameCounter(0),
    m_log(log)
{
    m_log.log(2, "StretchCalculator: useHardPeaks", useHardPeaks);
}    

StretchCalculator::~StretchCalculator()
{
}

void
StretchCalculator::setKeyFrameMap(const std::map<size_t, size_t> &mapping)
{
    m_keyFrameMap = mapping;

    // Ensure we always have a 0 -> 0 mapping. If there's nothing in
    // the map at all, don't need to worry about this (empty map is
    // handled separately anyway)
    if (!m_keyFrameMap.empty()) {
        if (m_keyFrameMap.find(0) == m_keyFrameMap.end()) {
            m_keyFrameMap[0] = 0;
        }
    }
}

void
StretchCalculator::setSilenceIntervals(const std::vector<SilenceIntervalRange> &intervals)
{
    m_silenceIntervals = intervals;
}

namespace {

// Allocate an exact integer budget among n slots, with each slot
// receiving at least one unit when budget >= n.  When weights are
// supplied, shares are proportional to them (largest-remainder
// rounding); otherwise the budget is split evenly.  The returned
// values sum to budget (or as close as the positive-minimum rule
// allows in the degenerate budget < n case).
std::vector<long long>
weightedIntegerShares(size_t n, long long budget,
                      const std::vector<long long> *weights)
{
    std::vector<long long> values(n, 0);
    if (n == 0 || budget <= 0) return values;

    std::vector<long long> w(n, 1);
    long long wsum = (long long)n;
    if (weights) {
        wsum = 0;
        for (size_t i = 0; i < n; ++i) {
            w[i] = std::max<long long>(1, (*weights)[i]);
            wsum += w[i];
        }
    }

    if (budget >= (long long)n) {
        // One unit per slot, then distribute the remainder by weight.
        long long extra = budget - (long long)n;
        std::vector<long long> floorShare(n, 0);
        std::vector<long long> remainder(n, 0);
        long long assigned = 0;
        for (size_t i = 0; i < n; ++i) {
            long long numerator = extra * w[i];
            floorShare[i] = numerator / wsum;
            remainder[i] = numerator % wsum;
            assigned += floorShare[i];
        }
        long long left = extra - assigned;
        std::vector<size_t> order(n);
        for (size_t i = 0; i < n; ++i) order[i] = i;
        std::sort(order.begin(), order.end(),
                  [&](size_t a, size_t b) { return remainder[a] > remainder[b]; });
        for (long long q = 0; q < left && q < (long long)n; ++q) {
            ++floorShare[order[(size_t)q]];
        }
        for (size_t i = 0; i < n; ++i) values[i] = 1 + floorShare[i];
    } else {
        // Degenerate case (budget smaller than the number of slots):
        // proportional rounding, allowing zero entries.
        long long assigned = 0;
        std::vector<long long> remainder(n, 0);
        for (size_t i = 0; i < n; ++i) {
            long long numerator = budget * w[i];
            values[i] = numerator / wsum;
            remainder[i] = numerator % wsum;
            assigned += values[i];
        }
        long long left = budget - assigned;
        std::vector<size_t> order(n);
        for (size_t i = 0; i < n; ++i) order[i] = i;
        std::sort(order.begin(), order.end(),
                  [&](size_t a, size_t b) { return remainder[a] > remainder[b]; });
        for (long long q = 0; q < left && q < (long long)n; ++q) {
            ++values[order[(size_t)q]];
        }
    }

    return values;
}

} // anonymous namespace

void
StretchCalculator::applySilencePriority(std::vector<int> &increments,
                                         size_t analysisWindowSize)
{
    if (m_silenceIntervals.empty() || increments.empty()) return;

    const size_t n = increments.size();
    const size_t inc = m_increment;
    if (inc == 0) return;

    struct Mark {
        size_t start;
        size_t end;
        double maxExpand;
        double maxCompress;
    };
    std::vector<Mark> marks;
    for (const SilenceIntervalRange &m : m_silenceIntervals) {
        if (m.endFrame <= m.startFrame) {
            m_log.log(0, "StretchCalculator: ignoring silence interval with end <= start",
                      double(m.startFrame), double(m.endFrame));
            continue;
        }
        double up = m.maxExpandRatio;
        double down = m.maxCompressRatio;
        if (!std::isfinite(up) || up < 1.0) up = 4.0;
        if (!std::isfinite(down) || down <= 0.0) down = 0.25;
        if (down > 1.0) down = 1.0;
        marks.push_back({m.startFrame, m.endFrame, up, down});
    }
    if (marks.empty()) return;

    std::sort(marks.begin(), marks.end(),
              [](const Mark &a, const Mark &b) { return a.start < b.start; });

    // Radius of the analysis window support around a chunk centre.
    // Chunks whose window reaches outside a marked piece are left on
    // the ordinary path (their FFT window already crosses into
    // voiced material).
    const size_t windowHalf = (analysisWindowSize > 0 ? analysisWindowSize / 2
                                                      : inc);

    // Anchor-bounded segment boundaries in chunk-index space.  User
    // key-frame anchors split the allocation; the implicit ends are
    // chunk 0 and chunk count.
    std::vector<size_t> bounds;
    bounds.push_back(0);
    bounds.push_back(n);
    if (!m_keyFrameMap.empty()) {
        for (const auto &kv : m_keyFrameMap) {
            size_t c = kv.first / inc;
            if (c > n) c = n;
            bounds.push_back(c);
        }
    }
    std::sort(bounds.begin(), bounds.end());
    bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());

    // Work on magnitudes; original signs (phase-reset markers) are
    // preserved when writing back.
    std::vector<long long> mag(n);
    for (size_t k = 0; k < n; ++k) {
        long long v = std::abs((long long)increments[k]);
        mag[k] = (v > 0 ? v : 1);
    }

    // owner[k] is the index of the mark owning chunk k (first mark
    // wins for overlapping intervals), or -1 for ordinary chunks.
    std::vector<int> owner(n, -1);

    for (size_t si = 0; si + 1 < bounds.size(); ++si) {

        const size_t L = bounds[si];
        const size_t R = bounds[si + 1];
        if (R <= L) continue;

        const size_t segFrameLo = L * inc;
        const size_t segFrameHi = R * inc;

        for (size_t mi = 0; mi < marks.size(); ++mi) {
            const Mark &mk = marks[mi];

            // Split the marker at the segment (anchor) boundary.
            size_t os = std::max(mk.start, segFrameLo);
            size_t oe = std::min(mk.end, segFrameHi);
            if (oe <= os) continue;

            // Chunk k's analysis window covers roughly
            // [k*inc - windowHalf, k*inc + windowHalf].  Keep only
            // chunks whose whole window lies inside the piece.
            long long firstNumer = (long long)os + (long long)windowHalf;
            size_t g0 = (size_t)((firstNumer + (long long)inc - 1)
                                 / (long long)inc); // ceil
            long long lastNumer = (long long)oe - (long long)windowHalf;
            size_t g1; // exclusive
            if (lastNumer < 0) {
                g1 = g0;
            } else {
                g1 = (size_t)(lastNumer / (long long)inc) + 1; // floor + 1
            }
            g0 = std::max(g0, L);
            g1 = std::min(g1, R);
            if (g1 <= g0) continue;

            for (size_t k = g0; k < g1; ++k) {
                if (owner[k] == -1) owner[k] = (int)mi;
            }
        }
    }

    // Process each anchor segment independently, conserving its
    // baseline increment total so every anchor endpoint is fixed.
    for (size_t si = 0; si + 1 < bounds.size(); ++si) {

        const size_t L = bounds[si];
        const size_t R = bounds[si + 1];
        if (R <= L) continue;

        long long D = 0; // baseline segment output budget (sum of magnitudes)
        for (size_t k = L; k < R; ++k) D += mag[k];

        const long long sourceSpan = (long long)(R - L) * (long long)inc;
        const long long delta = D - sourceSpan; // >0: lengthen, <0: shorten

        // Collect contiguous silence groups (a marker piece inside
        // this segment; a marker crossing an anchor appears as two
        // groups in two segments).
        struct Group {
            size_t g0, g1;
            size_t mark;
            long long unity;
        };
        std::vector<Group> groups;
        for (size_t k = L; k < R; ) {
            if (owner[k] == -1) { ++k; continue; }
            size_t g0 = k;
            int m = owner[k];
            while (k < R && owner[k] == m) ++k;
            size_t g1 = k;
            groups.push_back({g0, g1, (size_t)m,
                              (long long)(g1 - g0) * (long long)inc});
        }
        if (groups.empty()) continue; // segment has no marked silence:
                                      // leave the existing path untouched

        // Priority allocation of the segment delta to the groups,
        // each bounded by its own expand/compress ratio.  Fill in
        // source order; whatever the groups cannot take remains for
        // the ordinary chunks below.
        std::vector<long long> groupBudget(groups.size(), 0);
        long long silenceBudget = 0;

        if (delta >= 0) {
            long long remaining = delta;
            for (size_t gi = 0; gi < groups.size(); ++gi) {
                const Group &g = groups[gi];
                const Mark &mk = marks[g.mark];
                long long capExtra =
                    (long long)std::llround((double)g.unity * (mk.maxExpand - 1.0));
                long long take = std::min(remaining, capExtra);
                if (take < 0) take = 0;
                groupBudget[gi] = g.unity + take;
                silenceBudget += groupBudget[gi];
                remaining -= take;
            }
        } else {
            long long give = -delta;
            for (size_t gi = 0; gi < groups.size(); ++gi) {
                const Group &g = groups[gi];
                const Mark &mk = marks[g.mark];
                long long capGive =
                    g.unity - (long long)std::llround((double)g.unity * mk.maxCompress);
                if (capGive < 0) capGive = 0;
                long long taken = std::min(give, capGive);
                groupBudget[gi] = g.unity - taken;
                silenceBudget += groupBudget[gi];
                give -= taken;
            }
        }

        // Distribute each group's budget evenly (silence is
        // inaudible, so a smooth profile is safest for the OLA).
        for (size_t gi = 0; gi < groups.size(); ++gi) {
            const Group &g = groups[gi];
            size_t q = g.g1 - g.g0;
            std::vector<long long> shares =
                weightedIntegerShares(q, groupBudget[gi], nullptr);
            for (size_t j = 0; j < q; ++j) {
                mag[g.g0 + j] = std::max<long long>(1, shares[j]);
            }
        }

        // The remainder of the segment budget goes to the ordinary
        // (non-marked) chunks, following the baseline schedule shape.
        // Negative baseline entries are hard phase-reset markers:
        // keep their magnitudes exactly so transient alignment is
        // preserved; scale the flexible entries around them.
        long long normalBudget = D - silenceBudget;

        std::vector<size_t> fixedIdx;
        long long fixedSum = 0;
        std::vector<size_t> flexIdx;
        std::vector<long long> flexWeights;
        for (size_t k = L; k < R; ++k) {
            if (owner[k] != -1) continue;
            if (increments[k] < 0) {
                fixedIdx.push_back(k);
                fixedSum += mag[k];
            } else {
                flexIdx.push_back(k);
                flexWeights.push_back(mag[k]);
            }
        }

        if (!flexIdx.empty()) {
            long long flexBudget = normalBudget - fixedSum;
            if (flexBudget >= (long long)flexIdx.size()) {
                std::vector<long long> shares =
                    weightedIntegerShares(flexIdx.size(), flexBudget,
                                          &flexWeights);
                for (size_t i = 0; i < flexIdx.size(); ++i) {
                    mag[flexIdx[i]] = std::max<long long>(1, shares[i]);
                }
            } else {
                // Not enough budget for a positive unit per flexible
                // chunk: redistribute the whole normal pool by the
                // baseline weights across all ordinary chunks.
                std::vector<size_t> allIdx;
                std::vector<long long> allW;
                for (size_t k = L; k < R; ++k) {
                    if (owner[k] == -1) { allIdx.push_back(k); allW.push_back(mag[k]); }
                }
                std::vector<long long> shares =
                    weightedIntegerShares(allIdx.size(), normalBudget, &allW);
                for (size_t i = 0; i < allIdx.size(); ++i) {
                    mag[allIdx[i]] = std::max<long long>(1, shares[i]);
                }
            }
        } else {
            // Every ordinary chunk is a reset marker; leave their
            // magnitudes as the baseline set them.
            (void)fixedIdx;
        }

        // Final conservation reconciliation: the segment's absolute
        // increment sum must remain exactly D (anchor endpoints).
        long long sum = 0;
        for (size_t k = L; k < R; ++k) sum += mag[k];
        long long diff = D - sum;
        if (diff > 0) {
            std::vector<size_t> order;
            for (size_t k = L; k < R; ++k) order.push_back(k);
            std::sort(order.begin(), order.end(),
                      [&](size_t a, size_t b) { return mag[a] > mag[b]; });
            for (long long q = 0; q < diff; ++q) {
                mag[order[(size_t)(q % (long long)order.size())]] += 1;
            }
        } else if (diff < 0) {
            std::vector<size_t> order;
            for (size_t k = L; k < R; ++k) order.push_back(k);
            std::sort(order.begin(), order.end(),
                      [&](size_t a, size_t b) { return mag[a] > mag[b]; });
            long long need = -diff;
            for (size_t k : order) {
                while (need > 0 && mag[k] > 1) {
                    mag[k] -= 1;
                    --need;
                }
            }
            // If need remains, every entry is already at the minimum
            // of 1; the construction above prevents this in practice.
        }
    }

    // Write magnitudes back with the original sign (phase reset).
    for (size_t k = 0; k < n; ++k) {
        int value = (int)std::min<long long>(mag[k], 2000000000LL);
        increments[k] = (increments[k] < 0) ? -value : value;
    }

    m_log.log(2, "StretchCalculator: applied silence-priority allocation to",
              double(m_silenceIntervals.size()));
}

std::vector<int>
StretchCalculator::calculate(double ratio, size_t inputDuration,
                             const std::vector<float> &phaseResetDf)
{
    m_peaks = findPeaks(phaseResetDf);

    size_t totalCount = phaseResetDf.size();

    size_t outputDuration = lrint(inputDuration * ratio);

    m_log.log(1, "StretchCalculator::calculate: inputDuration and ratio", inputDuration, ratio);

    outputDuration = lrint((phaseResetDf.size() * m_increment) * ratio);

    m_log.log(1, "StretchCalculator::calculate: outputDuration rounds up from and to", inputDuration * ratio, outputDuration);
    m_log.log(1, "StretchCalculator::calculate: df size and increment", phaseResetDf.size(), m_increment);
    
    std::vector<Peak> peaks; // peak position (in chunks) and hardness
    std::vector<size_t> targets; // targets for mapping peaks (in samples)
    mapPeaks(peaks, targets, outputDuration, totalCount);

    m_log.log(2, "have fixed positions", peaks.size());

    size_t totalInput = 0, totalOutput = 0;

    std::vector<int> increments;

    for (size_t i = 0; i <= peaks.size(); ++i) {
        
        size_t regionStart, regionStartChunk, regionEnd, regionEndChunk;
        bool phaseReset = false;

        if (i == 0) {
            regionStartChunk = 0;
            regionStart = 0;
        } else {
            regionStartChunk = peaks[i-1].chunk;
            regionStart = targets[i-1];
            phaseReset = peaks[i-1].hard;
        }

        if (i == peaks.size()) {
            regionEndChunk = totalCount;
            regionEnd = outputDuration;
        } else {
            regionEndChunk = peaks[i].chunk;
            regionEnd = targets[i];
        }
        
        if (regionStartChunk > totalCount) regionStartChunk = totalCount;
        if (regionStart > outputDuration) regionStart = outputDuration;
        if (regionEndChunk > totalCount) regionEndChunk = totalCount;
        if (regionEnd > outputDuration) regionEnd = outputDuration;

        if (regionEndChunk < regionStartChunk) regionEndChunk = regionStartChunk;
        if (regionEnd < regionStart) regionEnd = regionStart;

        size_t regionDuration = regionEnd - regionStart;

        size_t nchunks = regionEndChunk - regionStartChunk;

        m_log.log(2, "region from and to (chunks)", regionStartChunk, regionEndChunk);
        m_log.log(2, "region from and to (samples)", regionStart, regionEnd);

        if (nchunks == 0) {
            m_log.log(2, "note: nchunks == 0");
            continue;
        }

        double per = double(regionDuration) / double(nchunks);
        double acc = 0.0;
        size_t nremaining = nchunks;
        size_t totalForRegion = 0;

        if (phaseReset) {
            size_t incr;
            if (nchunks > 1) {
                incr = m_increment;
                if (incr > regionDuration) {
                    incr = regionDuration;
                }
            } else {
                incr = regionDuration;
            }
            increments.push_back(- int64_t(incr));
            per = double(regionDuration - incr) / double(nchunks - 1);
            acc += incr;
            totalForRegion += incr;
            totalInput += m_increment;
            nremaining = nremaining - 1;
        }

        if (nremaining > 0) {
            for (size_t j = 0; j+1 < nremaining; ++j) {
                acc += per;
                size_t incr = size_t(round(acc - totalForRegion));
                increments.push_back(incr);
                totalForRegion += incr;
                totalInput += m_increment;
            }
            if (regionDuration > totalForRegion) {
                size_t final = regionDuration - totalForRegion;
                increments.push_back(final);
                totalForRegion += final;
                totalInput += m_increment;
            }
        }

        totalOutput += totalForRegion;
    }

    m_log.log(1, "total input (frames, chunks)", totalInput, totalInput / m_increment);
    m_log.log(1, "total output and achieved ratio", totalOutput, double(totalOutput)/double(totalInput));
    m_log.log(1, "ideal output", totalInput * ratio);
    
    return increments;
}

void
StretchCalculator::mapPeaks(std::vector<Peak> &peaks,
                            std::vector<size_t> &targets,
                            size_t outputDuration,
                            size_t totalCount)
{
    // outputDuration is in audio samples; totalCount is in chunks

    if (m_keyFrameMap.empty()) {
        // "normal" behaviour -- fixed points are strictly in
        // proportion
        peaks = m_peaks;
        for (size_t i = 0; i < peaks.size(); ++i) {
            targets.push_back
                (lrint((double(peaks[i].chunk) * outputDuration) / totalCount));
        }
        return;
    }

    // We have been given a set of source -> target sample frames in
    // m_keyFrameMap.  We want to ensure that (to the nearest chunk) these
    // are followed exactly, and any fixed points that we calculated
    // ourselves are interpolated in linear proportion in between.

    size_t peakidx = 0;
    std::map<size_t, size_t>::const_iterator mi = m_keyFrameMap.begin();

    // NB we know for certain we have a mapping from 0 -> 0 (or at
    // least, some mapping for source sample 0) because that is
    // enforced in setKeyFrameMap above.  However, we aren't guaranteed
    // to have a mapping for the total duration -- we will usually
    // need to assume it maps to the normal duration * ratio sample

    while (mi != m_keyFrameMap.end()) {

        // The map we've been given is from sample to sample, but
        // we can only map from chunk to sample.  We should perhaps
        // adjust the target sample to compensate for the discrepancy
        // between the chunk position and the exact requested source
        // sample.  But we aren't doing that yet.

        size_t sourceStartChunk = mi->first / m_increment;
        size_t sourceEndChunk = totalCount;

        size_t targetStartSample = mi->second;
        size_t targetEndSample = outputDuration;

        ++mi;
        if (mi != m_keyFrameMap.end()) {
            sourceEndChunk = mi->first / m_increment;
            targetEndSample = mi->second;
        }

        if (sourceStartChunk >= totalCount ||
            sourceStartChunk >= sourceEndChunk ||
            targetStartSample >= outputDuration ||
            targetStartSample >= targetEndSample) {
            m_log.log(0, "NOTE: ignoring key-frame mapping from chunk to sample", sourceStartChunk, targetStartSample);
            m_log.log(0, "(source or target chunk exceeds total count, or end is not later than start)");
            continue;
        }
        
        // one peak and target for the mapping, then one for each of
        // the computed peaks that appear before the following mapping

        Peak p;
        p.chunk = sourceStartChunk;
        p.hard = false; // mappings are in time only, not phase reset points
        peaks.push_back(p);
        targets.push_back(targetStartSample);

        m_log.log(2, "mapped key-frame chunk to frame", sourceStartChunk, targetStartSample);

        while (peakidx < m_peaks.size()) {

            size_t pchunk = m_peaks[peakidx].chunk;

            if (pchunk < sourceStartChunk) {
                // shouldn't happen, should have been dealt with
                // already -- but no harm in ignoring it explicitly
                ++peakidx;
                continue;
            }
            if (pchunk == sourceStartChunk) {
                // convert that last peak to a hard one, after all
                peaks[peaks.size()-1].hard = true;
                ++peakidx;
                continue;
            }
            if (pchunk >= sourceEndChunk) {
                // leave the rest for after the next mapping
                break;
            }
            p.chunk = pchunk;
            p.hard = m_peaks[peakidx].hard;

            double proportion =
                double(pchunk - sourceStartChunk) /
                double(sourceEndChunk - sourceStartChunk);
            
            size_t target =
                targetStartSample +
                lrint(proportion *
                      (targetEndSample - targetStartSample));

            if (target <= targets[targets.size()-1] + m_increment) {
                // peaks will become too close together afterwards, ignore
                ++peakidx;
                continue;
            }

            m_log.log(2, "mapped peak chunk to frame", pchunk, target);

            peaks.push_back(p);
            targets.push_back(target);
            ++peakidx;
        }
    }
}    

int64_t
StretchCalculator::expectedOutFrame(int64_t inFrame, double timeRatio)
{
    int64_t checkpointedAt = m_frameCheckpoint.first;
    int64_t checkpointed = m_frameCheckpoint.second;
    return int64_t(round(checkpointed + (inFrame - checkpointedAt) * timeRatio));
}

int
StretchCalculator::calculateSingle(double timeRatio,
                                   double effectivePitchRatio,
                                   float df,
                                   size_t inIncrement,
                                   size_t analysisWindowSize,
                                   size_t synthesisWindowSize,
                                   bool alignFrameStarts)
{
    double ratio = timeRatio / effectivePitchRatio;
    
    int increment = int(inIncrement);
    if (increment == 0) increment = m_increment;

    int outIncrement = lrint(increment * ratio); // the normal case
    bool isTransient = false;
    
    // We want to ensure, as close as possible, that the phase reset
    // points appear at the right audio frame numbers. To this end we
    // track the incoming frame number, its corresponding expected
    // output frame number, and the actual output frame number
    // projected based on the ratios provided.
    //
    // There are two subtleties:
    // 
    // (1) on a ratio change, we need to checkpoint the expected
    // output frame number reached so far and start counting again
    // with the new ratio. We could do this with a reset to zero, but
    // it's easier to reason about absolute input/output frame
    // matches, so for the moment at least we're doing this by
    // explicitly checkpointing the current numbers (hence the use of
    // the above expectedOutFrame() function which refers to the
    // last checkpointed values).
    //
    // (2) in the case of a pitch shift in a configuration where
    // resampling occurs after stretching, all of our output
    // increments will be effectively modified by resampling after we
    // return. This is why we separate out timeRatio and
    // effectivePitchRatio arguments - the former is the ratio that
    // has already been applied and the latter is the ratio that will
    // be applied by any subsequent resampling step (which will be 1.0
    // / pitchScale if resampling is happening after stretching). So
    // the overall ratio is timeRatio / effectivePitchRatio.

    bool ratioChanged = (!m_justReset) && (ratio != m_prevRatio);
    m_justReset = false;
    
    if (ratioChanged) {
        // Reset our frame counters from the ratio change.

        // m_outFrameCounter tracks the frames counted at output from
        // this function, which normally precedes resampling - hence
        // the use of timeRatio rather than ratio here

        m_log.log(2, "StretchCalculator: ratio changed from and to", m_prevRatio, ratio);

        int64_t toCheckpoint = expectedOutFrame
            (m_inFrameCounter, m_prevTimeRatio);
        m_frameCheckpoint =
            std::pair<int64_t, int64_t>(m_inFrameCounter, toCheckpoint);
    }
    
    m_prevRatio = ratio;
    m_prevTimeRatio = timeRatio;

    if (m_log.getDebugLevel() > 2) {
        std::ostringstream os;
        os << "StretchCalculator::calculateSingle: timeRatio = "
           << timeRatio << ", effectivePitchRatio = "
           << effectivePitchRatio << " (that's 1.0 / "
           << (1.0 / effectivePitchRatio)
           << "), ratio = " << ratio << ", df = " << df
           << ", inIncrement = " << inIncrement
           << ", default outIncrement = " << outIncrement
           << ", analysisWindowSize = " << analysisWindowSize
           << ", synthesisWindowSize = " << synthesisWindowSize
           << "\n";

        os << "inFrameCounter = " << m_inFrameCounter
           << ", outFrameCounter = " << m_outFrameCounter
           << "\n";

        os << "The next sample out is input sample " << m_inFrameCounter << "\n";
        m_log.log(3, os.str().c_str());
    }

    int64_t intended, projected;
    if (alignFrameStarts) { // R3
        intended = expectedOutFrame(m_inFrameCounter, timeRatio);
        projected =
            int64_t(round(m_outFrameCounter));
    } else { // R2
        intended = expectedOutFrame
            (m_inFrameCounter + analysisWindowSize/4, timeRatio);
        projected =
            int64_t(round(m_outFrameCounter +
                          (synthesisWindowSize/4 * effectivePitchRatio)));
    }

    int64_t divergence = projected - intended;

    m_log.log(3, "for current frame + quarter frame: intended vs projected", intended, projected);
    m_log.log(3, "divergence", divergence);
    
    // In principle, the threshold depends on chunk size: larger chunk
    // sizes need higher thresholds.  Since chunk size depends on
    // ratio, I suppose we could in theory calculate the threshold
    // from the ratio directly.  For the moment we're happy if it
    // works well in common situations.

    float transientThreshold = 0.35f;
//    if (ratio > 1) transientThreshold = 0.25f;

    if (m_useHardPeaks && df > m_prevDf * 1.1f && df > transientThreshold) {
        if (divergence > 1000 || divergence < -1000) {
            m_log.log(2, "StretchCalculator::calculateSingle: transient, but we're not permitting it because the divergence is too great", divergence);
        } else {
            isTransient = true;
        }
    }

    m_log.log(3, "df and prevDf", df, m_prevDf);

    m_prevDf = df;

    if (m_transientAmnesty > 0) {
        if (isTransient) {
            m_log.log(2, "StretchCalculator::calculateSingle: transient, but we have an amnesty: df and threshold", df, transientThreshold);
            isTransient = false;
        }
        --m_transientAmnesty;
    }
            
    if (isTransient) {
        m_log.log(2, "StretchCalculator::calculateSingle: transient: df and threshold", df, transientThreshold);

        // as in offline mode, 0.05 sec approx min between transients
        m_transientAmnesty =
            lrint(ceil(double(m_sampleRate) / (20 * double(increment))));

        outIncrement = increment;

    } else {

        double recovery = 0.0;
        if (divergence > 1000 || divergence < -1000) {
            recovery = divergence / ((m_sampleRate / 10.0) / increment);
        } else if (divergence > 100 || divergence < -100) {
            recovery = divergence / ((m_sampleRate / 20.0) / increment);
        } else {
            recovery = divergence / 4.0;
        }

        int incr = lrint(outIncrement - recovery);

        int level = (divergence != 0 ? 2 : 3);
        m_log.log(level, "divergence and recovery", divergence, recovery);
        m_log.log(level, "outIncrement and adjusted incr", outIncrement, incr);

        int minIncr = lrint(increment * ratio * 0.3);
        int maxIncr = lrint(increment * ratio * 2);
        
        if (incr < minIncr) {
            incr = minIncr;
        } else if (incr > maxIncr) {
            incr = maxIncr;
        }

        m_log.log(level, "clamped into", minIncr, maxIncr);
        m_log.log(level, "giving incr", incr);

        if (incr < 0) {
            m_log.log(0, "WARNING: internal error: incr < 0 in calculateSingle");
            outIncrement = 0;
        } else {
            outIncrement = incr;
        }
    }

    m_log.log(2, "StretchCalculator::calculateSingle: returning isTransient and outIncrement", isTransient, outIncrement);

    m_inFrameCounter += inIncrement;
    m_outFrameCounter += outIncrement * effectivePitchRatio;
    
    if (isTransient) {
        return -outIncrement;
    } else {
        return outIncrement;
    }
}

void
StretchCalculator::reset()
{
    m_prevDf = 0;
    m_prevRatio = 1.0;
    m_prevTimeRatio = 1.0;
    m_inFrameCounter = 0;
    m_frameCheckpoint = std::pair<int64_t, int64_t>(0, 0);
    m_outFrameCounter = 0.0;
    m_transientAmnesty = 0;
    m_keyFrameMap.clear();
    m_silenceIntervals.clear();

    m_justReset = true;
}

std::vector<StretchCalculator::Peak>
StretchCalculator::findPeaks(const std::vector<float> &rawDf)
{
    std::vector<float> df = smoothDF(rawDf);

    // We distinguish between "soft" and "hard" peaks.  A soft peak is
    // simply the result of peak-picking on the smoothed onset
    // detection function, and it represents any (strong-ish) onset.
    // We aim to ensure always that soft peaks are placed at the
    // correct position in time.  A hard peak is where there is a very
    // rapid rise in detection function, and it presumably represents
    // a more broadband, noisy transient.  For these we perform a
    // phase reset (if in the appropriate mode), and we locate the
    // reset at the first point where we notice enough of a rapid
    // rise, rather than necessarily at the peak itself, in order to
    // preserve the shape of the transient.
            
    std::set<size_t> hardPeakCandidates;
    std::set<size_t> softPeakCandidates;

    if (m_useHardPeaks) {

        // 0.05 sec approx min between hard peaks
        size_t hardPeakAmnesty = lrint(ceil(double(m_sampleRate) /
                                            (20 * double(m_increment))));
        size_t prevHardPeak = 0;

        m_log.log(2, "hardPeakAmnesty", hardPeakAmnesty);

        for (size_t i = 1; i + 1 < df.size(); ++i) {

            if (df[i] < 0.1) continue;
            if (df[i] <= df[i-1] * 1.1) continue;
            if (df[i] < 0.22) continue;

            if (!hardPeakCandidates.empty() &&
                i < prevHardPeak + hardPeakAmnesty) {
                continue;
            }

            bool hard = (df[i] > 0.4);

            if (hard) {
                m_log.log(2, "hard peak, df > absolute 0.4: chunk and df", i, df[i]);
            }

            if (!hard) {
                hard = (df[i] > df[i-1] * 1.4);

                if (hard) {
                    m_log.log(2, "hard peak, single rise of 40%: chunk and df", i, df[i]);
                }
            }

            if (!hard && i > 1) {
                hard = (df[i]   > df[i-1] * 1.2 &&
                        df[i-1] > df[i-2] * 1.2);

                if (hard) {
                    m_log.log(2, "hard peak, two rises of 20%: chunk and df", i, df[i]);
                }
            }

            if (!hard && i > 2) {
                // have already established that df[i] > df[i-1] * 1.1
                hard = (df[i] > 0.3 &&
                        df[i-1] > df[i-2] * 1.1 &&
                        df[i-2] > df[i-3] * 1.1);

                if (hard) {
                    m_log.log(2, "hard peak, three rises of 10%: chunk and df", i, df[i]);
                }
            }

            if (!hard) continue;

            size_t peakLocation = i;

            if (i + 1 < rawDf.size() &&
                rawDf[i + 1] > rawDf[i] * 1.4) {

                ++peakLocation;

                m_log.log(2, "big rise next, pushing hard peak forward to", peakLocation);
            }

            hardPeakCandidates.insert(peakLocation);
            prevHardPeak = peakLocation;
        }
    }

    size_t medianmaxsize = lrint(ceil(double(m_sampleRate) /
                                 double(m_increment))); // 1 sec ish

    m_log.log(2, "mediansize", medianmaxsize);
    if (medianmaxsize < 7) {
        medianmaxsize = 7;
        m_log.log(2, "adjusted mediansize", medianmaxsize);
    }

    int minspacing = lrint(ceil(double(m_sampleRate) /
                                (20 * double(m_increment)))); // 0.05 sec ish
    
    std::deque<float> medianwin;
    std::vector<float> sorted;
    int softPeakAmnesty = 0;

    for (size_t i = 0; i < medianmaxsize/2; ++i) {
        medianwin.push_back(0);
    }
    for (size_t i = 0; i < medianmaxsize/2 && i < df.size(); ++i) {
        medianwin.push_back(df[i]);
    }

    size_t lastSoftPeak = 0;

    for (size_t i = 0; i < df.size(); ++i) {
        
        size_t mediansize = medianmaxsize;

        if (medianwin.size() < mediansize) {
            mediansize = medianwin.size();
        }

        size_t middle = medianmaxsize / 2;
        if (middle >= mediansize) middle = mediansize-1;

        size_t nextDf = i + mediansize - middle;

        if (mediansize < 2) {
            if (mediansize > medianmaxsize) { // absurd, but never mind that
                medianwin.pop_front();
            }
            if (nextDf < df.size()) {
                medianwin.push_back(df[nextDf]);
            } else {
                medianwin.push_back(0);
            }
            continue;
        }

        sorted.clear();
        for (size_t j = 0; j < mediansize; ++j) {
            sorted.push_back(medianwin[j]);
        }
        std::sort(sorted.begin(), sorted.end());

        size_t n = 90; // percentile above which we pick peaks
        size_t index = (sorted.size() * n) / 100;
        if (index >= sorted.size()) index = sorted.size()-1;
        if (index == sorted.size()-1 && index > 0) --index;
        float thresh = sorted[index];

        if (medianwin[middle] > thresh &&
            medianwin[middle] > medianwin[middle-1] &&
            medianwin[middle] > medianwin[middle+1] &&
            softPeakAmnesty == 0) {

            size_t maxindex = middle;
            float maxval = medianwin[middle];

            for (size_t j = middle+1; j < mediansize; ++j) {
                if (medianwin[j] > maxval) {
                    maxval = medianwin[j];
                    maxindex = j;
                } else if (medianwin[j] < medianwin[middle]) {
                    break;
                }
            }

            size_t peak = i + maxindex - middle;

            if (softPeakCandidates.empty() || lastSoftPeak != peak) {
                m_log.log(2, "soft peak: chunk and median df", peak, medianwin[middle]);
                if (peak >= df.size()) {
                    m_log.log(2, "peak is beyond end");
                } else {
                    softPeakCandidates.insert(peak);
                    lastSoftPeak = peak;
                }
            }

            softPeakAmnesty = minspacing + maxindex - middle;
            m_log.log(3, "amnesty", softPeakAmnesty);

        } else if (softPeakAmnesty > 0) --softPeakAmnesty;

        if (mediansize >= medianmaxsize) {
            medianwin.pop_front();
        }
        if (nextDf < df.size()) {
            medianwin.push_back(df[nextDf]);
        } else {
            medianwin.push_back(0);
        }
    }

    std::vector<Peak> peaks;

    while (!hardPeakCandidates.empty() || !softPeakCandidates.empty()) {

        bool haveHardPeak = !hardPeakCandidates.empty();
        bool haveSoftPeak = !softPeakCandidates.empty();

        size_t hardPeak = (haveHardPeak ? *hardPeakCandidates.begin() : 0);
        size_t softPeak = (haveSoftPeak ? *softPeakCandidates.begin() : 0);

        Peak peak;
        peak.hard = false;
        peak.chunk = softPeak;

        bool ignore = false;

        if (haveHardPeak &&
            (!haveSoftPeak || hardPeak <= softPeak)) {
            m_log.log(3, "hard peak", hardPeak);
            peak.hard = true;
            peak.chunk = hardPeak;
            hardPeakCandidates.erase(hardPeakCandidates.begin());
        } else {
            m_log.log(3, "soft peak", softPeak);
            if (!peaks.empty() &&
                peaks[peaks.size()-1].hard &&
                peaks[peaks.size()-1].chunk + 3 >= softPeak) {
                m_log.log(3, "ignoring, as we just had a hard peak");
                ignore = true;
            }
        }            

        if (haveSoftPeak && peak.chunk == softPeak) {
            softPeakCandidates.erase(softPeakCandidates.begin());
        }

        if (!ignore) {
            peaks.push_back(peak);
        }
    }                

    return peaks;
}

std::vector<float>
StretchCalculator::smoothDF(const std::vector<float> &df)
{
    std::vector<float> smoothedDF;
    
    for (size_t i = 0; i < df.size(); ++i) {
        // three-value moving mean window for simple smoothing
        float total = 0.f, count = 0;
        if (i > 0) { total += df[i-1]; ++count; }
        total += df[i]; ++count;
        if (i+1 < df.size()) { total += df[i+1]; ++count; }
        float mean = total / count;
        smoothedDF.push_back(mean);
    }

    return smoothedDF;
}

}

