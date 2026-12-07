///////////////////////////////////////////////////////////////////////////
//
// Copyright (c) 2026, Industrial Light & Magic, a division of Lucas
// Digital Ltd. LLC
//
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
// *       Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
// *       Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
// *       Neither the name of Industrial Light & Magic nor the names of
// its contributors may be used to endorse or promote products derived
// from this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
///////////////////////////////////////////////////////////////////////////

#ifndef INCLUDED_IMF_DEEP_VOLUME_COMPACTION_H
#define INCLUDED_IMF_DEEP_VOLUME_COMPACTION_H

//----------------------------------------------------------------------------
//
//      Deep volume compaction report types
//
//      DeepImage::compactVolumes(epsilon) replaces maximal runs of
//      end-to-end touching uniform volume segments by the smallest number
//      of uniform volume segments whose continuous prefix RGBA curve stays
//      within epsilon of the original run curve.  This header defines the
//      report returned by that operation.
//
//      See ImfDeepImage.h for the entry point and
//      ImfDeepVolumeCompaction.md for the definition of the error metric
//      and the continuous-curve evaluation.
//
//----------------------------------------------------------------------------

#include "ImfUtilExport.h"

#include <string>
#include <vector>

OPENEXR_IMF_INTERNAL_NAMESPACE_HEADER_ENTER


//
// Which side of a depth discontinuity an error maximum was measured on.
//
// Volume prefix curves are continuous, but a surface sample is a step at
// its Z == ZBack depth: it contributes for d >= Z, so the left and right
// limits differ.  Error locations at such depths record the limit that
// achieves the reported error.
//

enum DeepVolumeErrorSide
{
    DEEP_VOLUME_ERROR_INTERIOR      = 0,  // extremum inside a depth interval
    DEEP_VOLUME_ERROR_LEFT_LIMIT     = 1,  // limit d -> z from below (surface off)
    DEEP_VOLUME_ERROR_RIGHT_LIMIT    = 2   // limit d -> z from above (surface on)
};


//
// A single located maximum absolute RGBA difference.
//
// `channel` is the name of one of the four compared premultiplied channels
// ("A", "R", "G" or "B").  `depth` is the depth d at which the difference is
// maximal and `error` is the maximum absolute difference for that channel.
// For surface-depth maxima `side` selects the left or right limit.
//

struct DeepVolumeErrorPoint
{
    int                 levelX;
    int                 levelY;
    int                 x;
    int                 y;
    std::string          channel;
    double              depth;
    int                 side;          // DeepVolumeErrorSide
    double              error;

    DeepVolumeErrorPoint ():
        levelX (0), levelY (0), x (0), y (0),
        channel (), depth (0.0), side (DEEP_VOLUME_ERROR_INTERIOR),
        error (0.0)
    {}
};


//
// One output sample (one segment of the compacted pixel) and the range of
// original samples that it replaces.
//
// Every output sample of every processed level appears exactly once in
// DeepVolumeCompactionReport::segments, in level (lx, ly), pixel (x, y)
// and output-index order.  For a preserved sample (a surface, a gap-bounded
// volume that could not be merged, or a singleton partition)
// originalBegin == originalEnd and `merged` is false; the stored values are
// the original values bit-for-bit.  For a merged group, originalBegin and
// originalEnd are inclusive indices into the original per-pixel sample
// list and the six stored floats are the replacement uniform volume.
//
// `localMaxError` / `localErrorPoint` describe the merge's own continuous
// comparison: the original group string (evaluated independently from
// transparent black) versus the stored replacement candidate, over the full
// interval [Z(originalBegin), ZBack(originalEnd)].  This is the per-merge
// epsilon-limited quantity.
//

struct DeepVolumeSegmentRecord
{
    int                 levelX;
    int                 levelY;
    int                 x;
    int                 y;
    unsigned int        outputIndex;

    unsigned int        originalBegin;  // inclusive original sample index
    unsigned int        originalEnd;    // inclusive original sample index
    bool                merged;         // originalBegin < originalEnd

    // Actual values stored in the DeepImage after publication.
    float               z;
    float               zBack;
    float               alpha;
    float               r;
    float               g;
    float               b;

    double              localMaxError;
    DeepVolumeErrorPoint localErrorPoint;

    DeepVolumeSegmentRecord ():
        levelX (0), levelY (0), x (0), y (0), outputIndex (0),
        originalBegin (0), originalEnd (0), merged (false),
        z (0.0f), zBack (0.0f), alpha (0.0f),
        r (0.0f), g (0.0f), b (0.0f),
        localMaxError (0.0), localErrorPoint ()
    {}
};


//
// Per-level bookkeeping.  All valid levels of the image (ONE_LEVEL,
// MIPMAP_LEVELS or RIPMAP_LEVELS) are processed.
//

struct DeepVolumeLevelReport
{
    int                 levelX;
    int                 levelY;
    int                 dataWindowMinX;
    int                 dataWindowMinY;
    int                 dataWindowMaxX;
    int                 dataWindowMaxY;
    unsigned long long  pixelCount;
    unsigned long long  nonEmptyPixelCount;
    unsigned long long  originalSampleCount;
    unsigned long long  outputSampleCount;

    DeepVolumeLevelReport ():
        levelX (0), levelY (0),
        dataWindowMinX (0), dataWindowMinY (0),
        dataWindowMaxX (-1), dataWindowMaxY (-1),
        pixelCount (0), nonEmptyPixelCount (0),
        originalSampleCount (0), outputSampleCount (0)
    {}
};


//
// The complete result of DeepImage::compactVolumes().
//
// originalSampleCount / outputSampleCount are summed over every valid
// level and every pixel in each level's data window (empty pixels count
// zero).  `segments` gives the provenance of every output sample.
//
// localMaxError is the worst per-output-segment merge error (the quantity
// bounded by epsilon for every accepted merge).
//
// globalMaxError is a SEPARATE, whole-pixel re-comparison performed after
// publication: the complete original pixel prefix curve (all volume runs,
// gaps and surface samples) versus the complete compacted output pixel
// curve, over the full depth span of the pixel, with left/right limits at
// surface depths.  Errors from adjacent merges can accumulate, so
// globalMaxError may be larger than epsilon; callers must not substitute
// the local bound for the whole-pixel bound.
//

struct DeepVolumeCompactionReport
{
    double                              epsilon;

    unsigned long long                  originalSampleCount;
    unsigned long long                  outputSampleCount;
    unsigned long long                  mergedSegmentCount;

    std::vector<DeepVolumeLevelReport>  levels;
    std::vector<DeepVolumeSegmentRecord> segments;

    DeepVolumeErrorPoint                localMaxError;
    DeepVolumeErrorPoint                globalMaxError;

    DeepVolumeCompactionReport ():
        epsilon (0.0),
        originalSampleCount (0),
        outputSampleCount (0),
        mergedSegmentCount (0),
        levels (), segments (),
        localMaxError (), globalMaxError ()
    {}

    // Number of samples removed from the image as a whole.
    unsigned long long samplesRemoved () const
    {
        return originalSampleCount - outputSampleCount;
    }
};


OPENEXR_IMF_INTERNAL_NAMESPACE_HEADER_EXIT

#endif
