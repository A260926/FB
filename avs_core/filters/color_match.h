// AviSynth+ ColorMatch filter
//
// Matches the joint (mean + full covariance) color distribution of a source
// clip to that of a reference clip in normalized BT.709 Y/Cb/Cr space, using
// the symmetric positive definite optimal transport (linear color transfer).
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

#ifndef __ColorMatch_h
#define __ColorMatch_h

#include <avisynth.h>

class ColorMatch : public GenericVideoFilter
{
public:
    ColorMatch(PClip source, PClip reference, double strength, IScriptEnvironment* env);

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override;

    int __stdcall SetCacheHints(int cachehints, int frame_range) override
    {
        AVS_UNUSED(frame_range);
        return cachehints == CACHE_GET_MTMODE ? MT_NICE_FILTER : 0;
    }

    static AVSValue Create(AVSValue args, void*, IScriptEnvironment* env);

private:
    PClip ref;
    double strength;
    bool single_frame_ref;

    bool src_is420;
    bool src_has_alpha;
};

#endif // __ColorMatch_h
