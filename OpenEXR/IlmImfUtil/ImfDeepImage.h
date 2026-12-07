///////////////////////////////////////////////////////////////////////////
//
// Copyright (c) 2014, Industrial Light & Magic, a division of Lucas
// Digital Ltd. LLC
// 
// All rights reserved.
// 
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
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
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
///////////////////////////////////////////////////////////////////////////

#ifndef INCLUDED_IMF_DEEP_IMAGE_H
#define INCLUDED_IMF_DEEP_IMAGE_H

//----------------------------------------------------------------------------
//
//      class DeepImage
//
//      For an explanation of images, levels and channels,
//      see the comments in header file Image.h.
//
//----------------------------------------------------------------------------

#include "ImfDeepImageLevel.h"
#include "ImfDeepVolumeCompaction.h"
#include "ImfImage.h"
#include "ImfUtilExport.h"

#include <ImfTileDescription.h>

OPENEXR_IMF_INTERNAL_NAMESPACE_HEADER_ENTER


class DeepImage : public Image
{
  public:

    //
    // Constructors and destructor.
    // The default constructor constructs an image with an empty data
    // window level mode ONE_LEVEL and level rounding mode ROUND_DOWN.
    //

  	IMFUTIL_EXPORT 
    DeepImage();

    IMFUTIL_EXPORT 
  	DeepImage(const IMATH_NAMESPACE::Box2i &dataWindow,
               LevelMode levelMode = ONE_LEVEL,
               LevelRoundingMode levelRoundingMode = ROUND_DOWN);

    IMFUTIL_EXPORT
  	virtual ~DeepImage();


    //
    // Compact consecutive touching uniform volume segments in every level
    // and every pixel of this image, in place.
    //
    // The image must contain exactly the six FLOAT channels Z, ZBack, A,
    // R, G, B, all with x and y sampling rate 1, and every sample must obey
    // the deep-volume layout rules (finite values, Z >= 0, strictly
    // increasing Z, non-overlapping [Z, ZBack] intervals, volume segments
    // with Z < ZBack and 0 <= A < 1 with 0 <= R,G,B <= A and zero colors
    // when A == 0, surface samples with Z == ZBack and A <= 1).  Any
    // violation, or a non-finite / negative epsilon, throws Iex::ArgExc
    // with a message locating the level, pixel and sample.
    //
    // Maximal runs of end-to-end touching volume segments (ZBack of one
    // sample exactly equal to Z of the next) are partitioned into the
    // minimum number of replacement uniform volume segments for which the
    // continuous prefix RGBA curve of each replacement stays within
    // epsilon (maximum absolute difference over the whole merged depth
    // interval, including analytically located interior extrema and the
    // FLOAT-rounded candidate values) of the original run curve.  Ties
    // between minimum-count partitions are resolved by the
    // lexicographically smallest sequence of original segment end indices.
    // Gaps and surface samples are barriers: they are preserved unchanged
    // and no sample is added or merged across them.
    //
    // The whole image is validated and planned before any sample count or
    // channel value is changed; a failure leaves sample counts, channel
    // values and image layout untouched.  On success the image keeps its
    // data window(s), level mode, rounding mode and channel attributes,
    // and all channels and levels remain owned by this DeepImage.  The
    // returned DeepVolumeCompactionReport carries the counts, the original
    // range of every output segment, the worst per-merge local error and a
    // separate whole-pixel global error re-comparison.
    //
    // epsilon is a per-merge-segment tolerance; the reported global error
    // of a complete output pixel can be larger because per-segment errors
    // can accumulate through subsequent over compositing.
    //

    IMFUTIL_EXPORT
    DeepVolumeCompactionReport
        compactVolumes (double epsilon);


    //
    // Accessing image levels by level number
    //

    IMFUTIL_EXPORT 
    virtual DeepImageLevel &        level(int l = 0);
    IMFUTIL_EXPORT 
    virtual const DeepImageLevel &  level(int l = 0) const;

    IMFUTIL_EXPORT 
    virtual DeepImageLevel &        level(int lx, int ly);
    IMFUTIL_EXPORT 
    virtual const DeepImageLevel &  level(int lx, int ly) const;

  protected:

    IMFUTIL_EXPORT 
  	virtual DeepImageLevel *
        newLevel (int lx, int ly, const IMATH_NAMESPACE::Box2i &dataWindow);
};


OPENEXR_IMF_INTERNAL_NAMESPACE_HEADER_EXIT

#endif
