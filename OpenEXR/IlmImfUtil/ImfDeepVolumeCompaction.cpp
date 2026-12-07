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
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
//
///////////////////////////////////////////////////////////////////////////

//----------------------------------------------------------------------------
//
//      DeepImage::compactVolumes(epsilon)
//
//      In-place compaction of runs of end-to-end touching uniform deep
//      volume segments.  The continuous prefix-RGBA error model, the
//      analytic interior-extremum search, the minimum-segment dynamic
//      program with lexicographic tie breaking, the transactional plan /
//      publish sequence and the final whole-pixel global re-comparison
//      all live in this file.  The public report types are declared in
//      ImfDeepVolumeCompaction.h.
//
//----------------------------------------------------------------------------

#include "ImfDeepImage.h"
#include "ImfDeepVolumeCompaction.h"

#include <Iex.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace IMATH_NAMESPACE;
using namespace IEX_NAMESPACE;
using namespace std;

OPENEXR_IMF_INTERNAL_NAMESPACE_SOURCE_ENTER

namespace {

//
// The four compared channels in prefix-RGBA order:
// index 0 = A (alpha), 1 = R, 2 = G, 3 = B (all premultiplied).
// The stored deep layout is Z, ZBack, A, R, G, B.
//

const int CH_A = 0;
const int CH_R = 1;
const int CH_G = 2;
const int CH_B = 3;

const char * const RGBA_CHANNEL_NAME[4] = {"A", "R", "G", "B"};

const char * const REQUIRED_CHANNEL_NAMES[6] =
    {"Z", "ZBack", "A", "R", "G", "B"};


//
// One sample of a deep pixel, promoted from the stored FLOAT values to
// double for the error mathematics.  The original float bits are retained
// so that unchanged / singleton output samples are published bit-for-bit.
//

struct VSample
{
    double              z;      // front depth  (stored Z)
    double              zb;     // back depth   (stored ZBack)
    double              a;      // segment alpha (A), 0 <= a <= 1
    array<double, 3>    c;      // premultiplied RGB (R, G, B)

    bool                surface;   // z == zb: a surface sample (step)

    float               fz;
    float               fzb;
    float               fa;
    float               fr;
    float               fg;
    float               fb;

    VSample ():
        z (0.0), zb (0.0), a (0.0),
        c {0.0, 0.0, 0.0},
        surface (false),
        fz (0.0f), fzb (0.0f), fa (0.0f),
        fr (0.0f), fg (0.0f), fb (0.0f)
    {}
};


//
// One output sample ready to be written into the DeepImage.
//

struct OutSample
{
    float z;
    float zb;
    float a;
    float r;
    float g;
    float b;
};


OutSample
outSampleFrom (const VSample &v)
{
    OutSample o;
    o.z  = v.fz;
    o.zb = v.fzb;
    o.a  = v.fa;
    o.r  = v.fr;
    o.g  = v.fg;
    o.b  = v.fb;
    return o;
}


VSample
curveSampleFrom (const OutSample &o)
{
    VSample v;
    v.fz  = o.z;
    v.fzb = o.zb;
    v.fa  = o.a;
    v.fr  = o.r;
    v.fg  = o.g;
    v.fb  = o.b;
    v.z   = static_cast<double> (o.z);
    v.zb  = static_cast<double> (o.zb);
    v.a   = static_cast<double> (o.a);
    v.c[0] = static_cast<double> (o.r);
    v.c[1] = static_cast<double> (o.g);
    v.c[2] = static_cast<double> (o.b);
    v.surface = (o.z == o.zb);
    return v;
}


//
// Argmax of the absolute difference between two prefix curves.
// perChannel[k] is the maximum for channel k; best is the overall maximum.
//

struct MaxHit
{
    double  perChannel[4];
    double  best;
    int     channel;
    double  depth;
    int     side;

    MaxHit ():
        perChannel {0.0, 0.0, 0.0, 0.0},
        best (-1.0),
        channel (CH_A),
        depth (0.0),
        side (DEEP_VOLUME_ERROR_INTERIOR)
    {}
};


//
// Front-to-back premultiplied over composition of one complete sample onto
// an accumulated premultiplied RGBA background.  The new sample is behind
// the existing background, so the background alpha is captured before the
// update.
//

void
overFull (double bg[4], const VSample &s)
{
    const double bgA = bg[CH_A];

    bg[CH_A] = bgA + (1.0 - bgA) * s.a;

    for (int k = 0; k < 3; ++k)
        bg[CH_R + k] = bg[CH_R + k] + (1.0 - bgA) * s.c[k];
}


//
// Local alpha accumulated inside a uniform volume segment at fraction f
// of its [Z, ZBack] span:  alpha(f) = 1 - (1 - A)^f.
//
// At f == 0 the local contribution is zero; at f == 1 the whole segment
// is complete and the local alpha is exactly the stored A (so endpoint
// evaluations reproduce the stored sample values instead of going through
// a log/exp round trip).
//

double
localAlpha (double a, double f)
{
    if (f <= 0.0)
        return 0.0;

    if (f >= 1.0)
        return a;

    if (a == 0.0)
        return 0.0;

    return 1.0 - pow (1.0 - a, f);
}


//
// Evaluate the continuous prefix RGBA of an ordered sample list at depth d.
//
// A volume segment (z < zb) contributes its partial uniform profile while
// d is inside [z, zb]; before z it contributes nothing and at/after zb it
// contributes its complete stored sample.  A surface sample (z == zb) is a
// step: with the LEFT limit it contributes only when z < d, with the RIGHT
// (and interior) convention it contributes when z <= d, matching the rule
// "surface contributes for d >= Z".
//

void
evalPrefix (const vector<VSample> &samples,
            double d,
            int side,
            double out[4])
{
    out[CH_A] = out[CH_R] = out[CH_G] = out[CH_B] = 0.0;

    for (size_t i = 0; i < samples.size (); ++i)
    {
        const VSample &v = samples[i];

        if (v.surface)
        {
            if (side == DEEP_VOLUME_ERROR_LEFT_LIMIT)
            {
                if (!(v.z < d))
                    continue;
            }
            else
            {
                if (!(v.z <= d))
                    continue;
            }

            overFull (out, v);
        }
        else if (d <= v.z)
        {
            // At d == Z the segment is at fraction 0 and contributes zero.
            continue;
        }
        else if (d >= v.zb)
        {
            overFull (out, v);
        }
        else
        {
            const double width = v.zb - v.z;
            const double f = (d - v.z) / width;
            const double u = localAlpha (v.a, f);

            double add[4];
            add[CH_A] = u;

            if (v.a > 0.0)
            {
                const double invA = 1.0 / v.a;
                for (int k = 0; k < 3; ++k)
                    add[CH_R + k] = (v.c[k] * invA) * u;
            }
            else
            {
                add[CH_R] = add[CH_G] = add[CH_B] = 0.0;
            }

            const double bgA = out[CH_A];
            out[CH_A] = bgA + (1.0 - bgA) * add[CH_A];
            for (int k = 0; k < 3; ++k)
                out[CH_R + k] =
                    out[CH_R + k] + (1.0 - bgA) * add[CH_R + k];
        }
    }
}


void
considerPoint (const vector<VSample> &curveA,
               const vector<VSample> &curveB,
               double d,
               int side,
               MaxHit &hit)
{
    double a[4], b[4];
    evalPrefix (curveA, d, side, a);
    evalPrefix (curveB, d, side, b);

    for (int k = 0; k < 4; ++k)
    {
        const double e = fabs (a[k] - b[k]);

        if (e > hit.perChannel[k])
            hit.perChannel[k] = e;

        if (e > hit.best)
        {
            hit.best = e;
            hit.channel = k;
            hit.depth = d;
            hit.side = side;
        }
    }
}


//
// Symbolic form of one prefix curve on a depth interval [L, R] that lies
// between consecutive breakpoints of the two compared curves.  On such an
// interval at most one volume segment of the curve is partially active; all
// samples completed at L form a constant background.  For channel k the
// curve is then
//
//     P_k(d) = base_k + amp_k * exp(-rate * (d - z0))
//
// with a single shared rate (the volume density rate) for all four
// channels; when no segment is active the piece is constant (amp == 0).
//

struct CurvePiece
{
    bool        active;
    double      base[4];
    double      amp[4];
    double      rate;
    double      z0;

    CurvePiece ():
        active (false),
        base {0.0, 0.0, 0.0, 0.0},
        amp {0.0, 0.0, 0.0, 0.0},
        rate (0.0),
        z0 (0.0)
    {}
};


CurvePiece
buildPiece (const vector<VSample> &curve, double L, double R)
{
    CurvePiece piece;

    double bg[4] = {0.0, 0.0, 0.0, 0.0};

    // Samples fully established at L (right-continuous convention at a
    // breakpoint: surfaces at depth L are on, volumes ending at L are
    // complete).
    for (size_t i = 0; i < curve.size (); ++i)
    {
        const VSample &v = curve[i];
        const bool completeAtL =
            v.surface ? (v.z <= L) : (v.zb <= L);

        if (completeAtL)
            overFull (bg, v);
    }

    // The unique volume segment whose interior overlaps (L, R).  The
    // breakpoint union guarantees there is at most one.
    const VSample *active = 0;
    for (size_t i = 0; i < curve.size (); ++i)
    {
        const VSample &v = curve[i];
        if (!v.surface && v.z < R && v.zb > L)
        {
            active = &v;
            break;
        }
    }

    if (active == 0)
    {
        for (int k = 0; k < 4; ++k)
            piece.base[k] = bg[k];
        return piece;
    }

    piece.active = true;
    piece.z0 = active->z;
    piece.rate = (active->a > 0.0)
                 ? -log1p (-active->a) / (active->zb - active->z)
                 : 0.0;

    const double bgA = bg[CH_A];

    for (int k = 0; k < 4; ++k)
    {
        // Multiplier K of the local alpha profile u(d):
        //   alpha channel:        K = 1
        //   premultiplied color:  K = RGB / A
        double K = 0.0;
        if (k == CH_A)
            K = 1.0;
        else if (active->a > 0.0)
            K = active->c[k - 1] / active->a;

        // P_k = bg_k + (1 - bgA) * K * (1 - E),
        // E = exp(-rate * (d - z0)).
        piece.base[k] = bg[k] + (1.0 - bgA) * K;
        piece.amp[k]  = -(1.0 - bgA) * K;
    }

    return piece;
}


//
// Maximum absolute RGBA difference between two prefix curves over
// [d0, d1].
//
// The difference on every open interval between consecutive breakpoints is
// a sum of a constant and at most two exponentials (one per curve).  Its
// maximum absolute value is attained at an interval endpoint (a breakpoint,
// evaluated with both one-sided limits so surface steps are handled) or at
// a stationary point of the signed difference.  The stationary equation is
// solved analytically: it has at most one solution per interval and
// channel, so no fixed-density sampling can miss an interior extremum.
//

void
maxCurveDifference (const vector<VSample> &curveA,
                     const vector<VSample> &curveB,
                     double d0,
                     double d1,
                     MaxHit &hit)
{
    vector<double> breaks;
    breaks.reserve (2 * (curveA.size () + curveB.size ()) + 2);
    breaks.push_back (d0);
    breaks.push_back (d1);

    for (size_t i = 0; i < curveA.size (); ++i)
    {
        breaks.push_back (curveA[i].z);
        breaks.push_back (curveA[i].zb);
    }
    for (size_t i = 0; i < curveB.size (); ++i)
    {
        breaks.push_back (curveB[i].z);
        breaks.push_back (curveB[i].zb);
    }

    sort (breaks.begin (), breaks.end ());
    breaks.erase (unique (breaks.begin (), breaks.end ()), breaks.end ());

    // Every breakpoint: both one-sided limits.  This covers all interval
    // endpoints and the left/right values at surface depths.
    for (size_t i = 0; i < breaks.size (); ++i)
    {
        const double d = breaks[i];
        if (d < d0 || d > d1)
            continue;

        considerPoint (curveA, curveB, d,
                       DEEP_VOLUME_ERROR_LEFT_LIMIT, hit);
        considerPoint (curveA, curveB, d,
                       DEEP_VOLUME_ERROR_RIGHT_LIMIT, hit);
    }

    for (size_t bi = 0; bi + 1 < breaks.size (); ++bi)
    {
        const double L = breaks[bi];
        const double R = breaks[bi + 1];

        if (!(R > L) || R < d0 || L > d1)
            continue;

        const CurvePiece pa = buildPiece (curveA, L, R);
        const CurvePiece pb = buildPiece (curveB, L, R);

        for (int k = 0; k < 4; ++k)
        {
            // delta(d) = D + alpha * exp(-rA*(d-zA))
            //                + beta  * exp(-rB*(d-zB))
            const double D = pa.base[k] - pb.base[k];
            (void) D;

            const double alpha = pa.amp[k];
            const double rA    = pa.rate;
            const double zA    = pa.z0;

            const double beta  = -pb.amp[k];
            const double rB    = pb.rate;
            const double zB    = pb.z0;

            // delta'(d) = 0  <=>
            //   G_A * exp(-rA*d) + G_B * exp(-rB*d) = 0
            // with G_X = coefficient * rate * exp(rate * zX).
            const double GA = alpha * rA * exp (rA * zA);
            const double GB = beta  * rB * exp (rB * zB);

            if (!(rA > 0.0) || !(rB > 0.0) ||
                GA == 0.0 || GB == 0.0 ||
                ((GA > 0.0) == (GB > 0.0)))
            {
                // No interior stationary root (monotone or constant).
                continue;
            }

            if (rA == rB)
            {
                // The two exponentials share a rate; a root exists only
                // when the derivative is identically zero.
                continue;
            }

            const double ratio = -GB / GA;   // positive because signs differ
            if (!(ratio > 0.0) || !isfinite (ratio))
                continue;

            const double dStar = log (ratio) / (rB - rA);

            if (isfinite (dStar) && dStar > L && dStar < R)
                considerPoint (curveA, curveB, dStar,
                               DEEP_VOLUME_ERROR_INTERIOR, hit);
        }
    }
}


//
// The result of judging one candidate merge group: the stored replacement
// sample (FLOAT-rounded terminal over value), whether its alpha rounds to
// 1 (which makes the merge unavailable by specification), and the
// continuous error maxima.
//

struct GroupEvaluation
{
    OutSample   out;
    bool        alphaBecomesOne;
    MaxHit      hit;

    GroupEvaluation ():
        out {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
        alphaBecomesOne (false)
    {}

    bool legalFor (double epsilon) const
    {
        if (alphaBecomesOne)
            return false;

        for (int k = 0; k < 4; ++k)
        {
            if (hit.perChannel[k] > epsilon)
                return false;
        }
        return true;
    }
};


//
// Build the candidate for replacing original samples [i, j] (inclusive)
// by one uniform volume segment.  RGBA is the front-to-back over result
// of the whole string computed in double and then converted to the actual
// stored FLOAT values; Z/ZBack are the untouched endpoint floats.  The
// continuous comparison is run against the FLOAT-rounded candidate.
//

GroupEvaluation
evaluateGroup (const vector<VSample> &samples, int i, int j)
{
    GroupEvaluation ge;

    double terminal[4] = {0.0, 0.0, 0.0, 0.0};
    for (int q = i; q <= j; ++q)
        overFull (terminal, samples[q]);

    const float ca = static_cast<float> (terminal[CH_A]);
    const float cr = static_cast<float> (terminal[CH_R]);
    const float cg = static_cast<float> (terminal[CH_G]);
    const float cb = static_cast<float> (terminal[CH_B]);

    ge.out.z  = samples[i].fz;
    ge.out.zb = samples[j].fzb;
    ge.out.a  = ca;
    ge.out.r  = cr;
    ge.out.g  = cg;
    ge.out.b  = cb;

    // A replacement volume whose stored alpha rounds to 1 is not a legal
    // compacted volume (the input contract only permits A == 1 on surface
    // samples); the group is unavailable even if the double candidate
    // looked accurate.
    ge.alphaBecomesOne = (ca == 1.0f);

    vector<VSample> originalGroup;
    originalGroup.reserve (static_cast<size_t> (j - i + 1));
    for (int q = i; q <= j; ++q)
        originalGroup.push_back (samples[q]);

    vector<VSample> candidate;
    candidate.push_back (curveSampleFrom (ge.out));

    maxCurveDifference (originalGroup,
                        candidate,
                        samples[i].z,
                        samples[j].zb,
                        ge.hit);

    return ge;
}


//
// One planned output segment: the original index range it replaces, the
// values to publish and the merge error evaluation.
//

struct SegPlan
{
    unsigned int    begin;
    unsigned int    end;
    bool            merged;
    OutSample       out;
    MaxHit          hit;
};


//
// One planned pixel: its validated original samples and its ordered output
// segment plan.
//

struct PixelPlan
{
    int                 x;
    int                 y;
    vector<VSample>     original;
    vector<SegPlan>     segments;
};


//
// Validate the six fixed channels of a level: exactly Z, ZBack, A, R, G, B,
// all FLOAT with x/y sampling rate 1.  Anything else is a locatable error.
//

void
validateLevelChannels (DeepImage &image,
                       DeepImageLevel &level,
                       int lx, int ly)
{
    set<string> present;

    for (DeepImageLevel::Iterator it = level.begin ();
         it != level.end ();
         ++it)
    {
        present.insert (it.name ());
    }

    for (int c = 0; c < 6; ++c)
    {
        const string name = REQUIRED_CHANNEL_NAMES[c];

        if (present.find (name) == present.end ())
        {
            ostringstream found;
            for (set<string>::const_iterator it = present.begin ();
                 it != present.end (); ++it)
            {
                if (it != present.begin ())
                    found << ", ";
                found << "\"" << *it << "\"";
            }

            THROW (ArgExc,
                   "DeepImage::compactVolumes: level (" << lx << ", " << ly
                   << ") must contain exactly the six FLOAT channels "
                      "Z, ZBack, A, R, G and B (sampling rate 1); "
                      "channel \"" << name << "\" is missing. "
                      "Channels present: " << found.str () << ".");
        }

        DeepImageChannel *ch = level.findChannel (name);
        if (ch == 0)
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: level (" << lx << ", " << ly
                   << ") channel \"" << name << "\" could not be found.");
        }

        if (ch->pixelType () != FLOAT)
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: level (" << lx << ", " << ly
                   << ") channel \"" << name << "\" has pixel type "
                   << static_cast<int> (ch->pixelType ())
                   << " but compactVolumes only supports FLOAT channels.");
        }

        // The concrete deep channel always reports the per-pixel sampling
        // (1,1); the image-level channel description carries the sampling
        // requested at insertion / read from the file header.  Check both.
        int cfgXS = 1, cfgYS = 1;
        const bool hasInfo = image.channelSampling (name, cfgXS, cfgYS);

        if (ch->xSampling () != 1 || ch->ySampling () != 1 ||
            (hasInfo && (cfgXS != 1 || cfgYS != 1)))
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: level (" << lx << ", " << ly
                   << ") channel \"" << name << "\" has sampling rates "
                   << cfgXS << " x " << cfgYS
                   << " but compactVolumes requires sampling rate 1 in "
                      "both directions.");
        }
    }

    if (present.size () != 6)
    {
        for (set<string>::const_iterator it = present.begin ();
             it != present.end (); ++it)
        {
            bool required = false;
            for (int c = 0; c < 6; ++c)
            {
                if (*it == REQUIRED_CHANNEL_NAMES[c])
                    required = true;
            }

            if (!required)
            {
                THROW (ArgExc,
                       "DeepImage::compactVolumes: level (" << lx << ", "
                       << ly << ") contains unexpected extra channel \""
                       << *it << "\"; only Z, ZBack, A, R, G and B are "
                          "supported.");
            }
        }
    }
}


//
// Read and fully validate one pixel's sample list.  Every violation throws
// with the level, pixel and sample index.
//

vector<VSample>
readAndValidatePixel (DeepImageLevel &level,
                      int lx, int ly,
                      int x, int y)
{
    DeepFloatChannel &zCh   = level.typedChannel<float> ("Z");
    DeepFloatChannel &zbCh  = level.typedChannel<float> ("ZBack");
    DeepFloatChannel &aCh   = level.typedChannel<float> ("A");
    DeepFloatChannel &rCh   = level.typedChannel<float> ("R");
    DeepFloatChannel &gCh   = level.typedChannel<float> ("G");
    DeepFloatChannel &bCh   = level.typedChannel<float> ("B");

    const unsigned int count = level.sampleCounts () (x, y);

    const float *zP  = zCh (x, y);
    const float *zbP = zbCh (x, y);
    const float *aP  = aCh (x, y);
    const float *rP  = rCh (x, y);
    const float *gP  = gCh (x, y);
    const float *bP  = bCh (x, y);

    vector<VSample> samples;
    samples.resize (count);

    for (unsigned int i = 0; i < count; ++i)
    {
        VSample &s = samples[i];

        s.fz  = zP[i];
        s.fzb = zbP[i];
        s.fa  = aP[i];
        s.fr  = rP[i];
        s.fg  = gP[i];
        s.fb  = bP[i];

        s.z   = static_cast<double> (s.fz);
        s.zb  = static_cast<double> (s.fzb);
        s.a   = static_cast<double> (s.fa);
        s.c[CH_R - 1] = static_cast<double> (s.fr);
        s.c[CH_G - 1] = static_cast<double> (s.fg);
        s.c[CH_B - 1] = static_cast<double> (s.fb);

        const char *where = 0;

        if (!isfinite (s.fz) || !isfinite (s.fzb) ||
            !isfinite (s.fa) || !isfinite (s.fr) ||
            !isfinite (s.fg) || !isfinite (s.fb))
        {
            where = "contains a non-finite value";
        }
        else if (s.fz < 0.0f)
        {
            where = "has Z < 0";
        }
        else if (s.fzb < s.fz)
        {
            where = "has ZBack < Z (depth interval is inverted)";
        }
        else if (s.fa < 0.0f || s.fa > 1.0f)
        {
            where = "has alpha A outside [0, 1]";
        }
        else if (s.fr < 0.0f || s.fr > s.fa ||
                 s.fg < 0.0f || s.fg > s.fa ||
                 s.fb < 0.0f || s.fb > s.fa)
        {
            where = "has a premultiplied RGB color outside [0, A]";
        }
        else if (s.fa == 0.0f &&
                 (s.fr != 0.0f || s.fg != 0.0f || s.fb != 0.0f))
        {
            where = "has A == 0 but non-zero RGB color";
        }
        else if (i > 0)
        {
            const VSample &prev = samples[i - 1];

            if (!(s.fz > prev.fz))
            {
                where = "has Z not strictly greater than the previous "
                        "sample (samples are out of order or repeated)";
            }
            else if (prev.fzb > s.fz)
            {
                where = "overlaps the previous sample's [Z, ZBack] "
                        "interval (intersecting deep samples are not "
                        "supported)";
            }
        }

        if (where != 0)
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: invalid deep volume at "
                   "level (" << lx << ", " << ly << ") pixel ("
                   << x << ", " << y << ") sample " << i << ": "
                   << where << " (Z=" << s.fz << ", ZBack=" << s.fzb
                   << ", A=" << s.fa << ", R=" << s.fr << ", G=" << s.fg
                   << ", B=" << s.fb << ").");
        }

        s.surface = (s.fzb == s.fz);

        if (!s.surface && s.fa >= 1.0f)
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: invalid deep volume at "
                   "level (" << lx << ", " << ly << ") pixel ("
                   << x << ", " << y << ") sample " << i << ": a volume "
                      "segment with Z < ZBack must have A < 1; A == 1 is "
                      "only allowed for Z == ZBack surface samples "
                      "(A=" << s.fa << ").");
        }
    }

    return samples;
}


//
// Partition one maximal touching volume run (original indices [r0, r1],
// inclusive) into the minimum number of legal replacement segments.  Among
// all minimum-count partitions the one with the lexicographically
// smallest sequence of original segment-end indices is chosen.
//
// Legality of every candidate group is precomputed with the continuous
// error test; a suffix dynamic program gives the minimum group count and a
// forward reconstruction that always takes the smallest feasible first end
// gives the required tie break.  A farthest-prefix greedy pass is not used
// because group legality is not monotone in the span and because greedy
// cannot honour the lexicographic tie rule.
//

void
planRun (PixelPlan &plan,
         const vector<VSample> &samples,
         int r0,
         int r1,
         double epsilon)
{
    const int L = r1 - r0 + 1;

    vector<vector<GroupEvaluation> > eval (
        L, vector<GroupEvaluation> (L));
    vector<vector<char> > legal (L, vector<char> (L, 0));

    for (int a = 0; a < L; ++a)
    {
        for (int b = a; b < L; ++b)
        {
            eval[a][b] = evaluateGroup (samples, r0 + a, r0 + b);
            legal[a][b] = eval[a][b].legalFor (epsilon) ? 1 : 0;
        }
    }

    const int INF = numeric_limits<int>::max () / 4;

    // best[a] = minimum number of groups partitioning local run [a, L-1].
    vector<int> best (L + 1, INF);
    best[L] = 0;

    for (int a = L - 1; a >= 0; --a)
    {
        for (int b = a; b < L; ++b)
        {
            if (legal[a][b] && best[b + 1] != INF)
                best[a] = min (best[a], 1 + best[b + 1]);
        }
    }

    if (best[0] == INF)
    {
        // Unreachable: every singleton group is legal (its candidate is the
        // unchanged original sample with zero comparison error).
        THROW (ArgExc,
               "DeepImage::compactVolumes: internal error: no legal "
               "partition for a touching volume run.");
    }

    // Reconstruct the lexicographically smallest end-index sequence.
    int a = 0;
    while (a < L)
    {
        const int groupsLeft = best[a];
        int chosen = -1;

        for (int b = a; b < L; ++b)
        {
            if (legal[a][b] && best[b + 1] == groupsLeft - 1)
            {
                chosen = b;
                break;  // smallest end index wins the lexicographic tie
            }
        }

        if (chosen < 0)
        {
            THROW (ArgExc,
                   "DeepImage::compactVolumes: internal error while "
                   "reconstructing the optimal volume partition.");
        }

        SegPlan seg;
        seg.begin  = static_cast<unsigned int> (r0 + a);
        seg.end    = static_cast<unsigned int> (r0 + chosen);
        seg.merged = (chosen > a);
        seg.out    = eval[a][chosen].out;
        seg.hit    = eval[a][chosen].hit;

        plan.segments.push_back (seg);
        a = chosen + 1;
    }
}


//
// Plan every output segment of one pixel: surfaces are preserved as
// singleton segments and split runs; maximal exact-touching volume runs
// are optimized by planRun; gaps (ZBack < next Z) split runs too.
//

void
planPixel (PixelPlan &plan, double epsilon)
{
    const vector<VSample> &s = plan.original;
    const int n = static_cast<int> (s.size ());

    int i = 0;
    while (i < n)
    {
        if (s[i].surface)
        {
            // Surface samples are barriers: preserved unchanged.
            GroupEvaluation ge = evaluateGroup (s, i, i);

            SegPlan seg;
            seg.begin  = static_cast<unsigned int> (i);
            seg.end    = static_cast<unsigned int> (i);
            seg.merged = false;
            seg.out    = outSampleFrom (s[i]);
            seg.hit    = ge.hit;

            plan.segments.push_back (seg);
            ++i;
            continue;
        }

        // Extend the maximal run of end-to-end touching volume segments.
        int j = i;
        while (j + 1 < n &&
               !s[j + 1].surface &&
               s[j].fzb == s[j + 1].fz)
        {
            ++j;
        }

        planRun (plan, s, i, j, epsilon);
        i = j + 1;
    }
}


void
fillErrorPoint (DeepVolumeErrorPoint &point,
                int lx, int ly, int x, int y,
                const MaxHit &hit)
{
    point.levelX = lx;
    point.levelY = ly;
    point.x = x;
    point.y = y;
    point.channel = RGBA_CHANNEL_NAME[hit.channel];
    point.depth = hit.depth;
    point.side = hit.side;
    point.error = hit.best;
}


} // anonymous namespace


//
// DeepImage::compactVolumes
//

DeepVolumeCompactionReport
DeepImage::compactVolumes (double epsilon)
{
    if (!isfinite (epsilon) || epsilon < 0.0)
    {
        THROW (ArgExc,
               "DeepImage::compactVolumes: epsilon must be a finite "
               "non-negative absolute RGBA error tolerance, got "
               << epsilon << ".");
    }

    //
    // Enumerate the valid levels of the image.  MIPMAP_LEVELS only has
    // diagonal (l, l) levels; RIPMAP_LEVELS has every (lx, ly) pair;
    // ONE_LEVEL has only (0, 0).
    //

    struct LevelRef
    {
        int               lx;
        int               ly;
        DeepImageLevel *  level;
    };

    vector<LevelRef> levelRefs;

    if (levelMode () == ONE_LEVEL)
    {
        levelRefs.push_back (LevelRef {0, 0, &level (0, 0)});
    }
    else if (levelMode () == MIPMAP_LEVELS)
    {
        const int n = numLevels ();
        for (int l = 0; l < n; ++l)
            levelRefs.push_back (LevelRef {l, l, &level (l, l)});
    }
    else // RIPMAP_LEVELS
    {
        const int nx = numXLevels ();
        const int ny = numYLevels ();
        for (int ly = 0; ly < ny; ++ly)
        {
            for (int lx = 0; lx < nx; ++lx)
                levelRefs.push_back (LevelRef {lx, ly, &level (lx, ly)});
        }
    }

    //
    // Phase 1: validate the whole image and build the complete plan in
    // private storage.  Nothing in the DeepImage is modified here, so any
    // validation / planning failure leaves counts, channels and layout
    // exactly as they were.
    //

    struct LevelPlan
    {
        int                             lx;
        int                             ly;
        DeepImageLevel *                level;
        Box2i                           dataWindow;
        vector<PixelPlan>               pixels;
        DeepVolumeLevelReport           report;
    };

    vector<LevelPlan> plans;
    plans.reserve (levelRefs.size ());

    for (size_t li = 0; li < levelRefs.size (); ++li)
    {
        const int lx = levelRefs[li].lx;
        const int ly = levelRefs[li].ly;
        DeepImageLevel &lvl = *levelRefs[li].level;

        validateLevelChannels (*this, lvl, lx, ly);

        LevelPlan lp;
        lp.lx = lx;
        lp.ly = ly;
        lp.level = &lvl;
        lp.dataWindow = lvl.dataWindow ();

        lp.report.levelX = lx;
        lp.report.levelY = ly;
        lp.report.dataWindowMinX = lp.dataWindow.min.x;
        lp.report.dataWindowMinY = lp.dataWindow.min.y;
        lp.report.dataWindowMaxX = lp.dataWindow.max.x;
        lp.report.dataWindowMaxY = lp.dataWindow.max.y;
        lp.report.pixelCount =
            static_cast<unsigned long long> (
                (lp.dataWindow.max.x - lp.dataWindow.min.x + 1) *
                (lp.dataWindow.max.y - lp.dataWindow.min.y + 1));

        SampleCountChannel &counts = lvl.sampleCounts ();

        for (int y = lp.dataWindow.min.y; y <= lp.dataWindow.max.y; ++y)
        {
            for (int x = lp.dataWindow.min.x; x <= lp.dataWindow.max.x; ++x)
            {
                const unsigned int count = counts (x, y);
                if (count == 0)
                    continue;

                PixelPlan pp;
                pp.x = x;
                pp.y = y;
                pp.original = readAndValidatePixel (lvl, lx, ly, x, y);

                lp.report.nonEmptyPixelCount += 1;
                lp.report.originalSampleCount +=
                    static_cast<unsigned long long> (pp.original.size ());

                planPixel (pp, epsilon);

                lp.report.outputSampleCount +=
                    static_cast<unsigned long long> (pp.segments.size ());

                lp.pixels.push_back (std::move (pp));
            }
        }

        plans.push_back (std::move (lp));
    }

    //
    // Phase 2: publish.  Compaction never increases a pixel's sample
    // count (every output segment covers at least one original sample),
    // so SampleCountChannel::set takes the shrink / equal path which only
    // updates the count and never reallocates or moves sample buffers.
    // We set every new count first and then overwrite all six channels of
    // every output list.  No temporary image is created and no channel or
    // level is replaced: every pointer and parent relationship stays valid.
    //

    for (size_t li = 0; li < plans.size (); ++li)
    {
        LevelPlan &lp = plans[li];
        DeepImageLevel &lvl = *lp.level;

        SampleCountChannel &counts = lvl.sampleCounts ();
        DeepFloatChannel &zCh  = lvl.typedChannel<float> ("Z");
        DeepFloatChannel &zbCh = lvl.typedChannel<float> ("ZBack");
        DeepFloatChannel &aCh  = lvl.typedChannel<float> ("A");
        DeepFloatChannel &rCh  = lvl.typedChannel<float> ("R");
        DeepFloatChannel &gCh  = lvl.typedChannel<float> ("G");
        DeepFloatChannel &bCh  = lvl.typedChannel<float> ("B");

        for (size_t pi = 0; pi < lp.pixels.size (); ++pi)
        {
            PixelPlan &pp = lp.pixels[pi];
            counts.set (pp.x, pp.y,
                        static_cast<unsigned int> (pp.segments.size ()));
        }

        for (size_t pi = 0; pi < lp.pixels.size (); ++pi)
        {
            PixelPlan &pp = lp.pixels[pi];

            float *zP  = zCh (pp.x, pp.y);
            float *zbP = zbCh (pp.x, pp.y);
            float *aP  = aCh (pp.x, pp.y);
            float *rP  = rCh (pp.x, pp.y);
            float *gP  = gCh (pp.x, pp.y);
            float *bP  = bCh (pp.x, pp.y);

            for (size_t k = 0; k < pp.segments.size (); ++k)
            {
                const OutSample &o = pp.segments[k].out;
                zP[k]  = o.z;
                zbP[k] = o.zb;
                aP[k]  = o.a;
                rP[k]  = o.r;
                gP[k]  = o.g;
                bP[k]  = o.b;
            }
        }
    }

    //
    // Phase 3: assemble the report and independently re-compare the full
    // published output pixel curves against the original pixel curves.
    // The output values are read back from the published DeepImage storage
    // so the global number describes the bytes now in the image.
    //

    DeepVolumeCompactionReport report;
    report.epsilon = epsilon;

    MaxHit overallLocal;
    MaxHit overallGlobal;

    for (size_t li = 0; li < plans.size (); ++li)
    {
        LevelPlan &lp = plans[li];
        DeepImageLevel &lvl = *lp.level;
        SampleCountChannel &counts = lvl.sampleCounts ();

        report.levels.push_back (lp.report);
        report.originalSampleCount += lp.report.originalSampleCount;
        report.outputSampleCount += lp.report.outputSampleCount;

        DeepFloatChannel &zCh  = lvl.typedChannel<float> ("Z");
        DeepFloatChannel &zbCh = lvl.typedChannel<float> ("ZBack");
        DeepFloatChannel &aCh  = lvl.typedChannel<float> ("A");
        DeepFloatChannel &rCh  = lvl.typedChannel<float> ("R");
        DeepFloatChannel &gCh  = lvl.typedChannel<float> ("G");
        DeepFloatChannel &bCh  = lvl.typedChannel<float> ("B");

        for (size_t pi = 0; pi < lp.pixels.size (); ++pi)
        {
            PixelPlan &pp = lp.pixels[pi];

            const unsigned int publishedCount = counts (pp.x, pp.y);
            if (publishedCount !=
                static_cast<unsigned int> (pp.segments.size ()))
            {
                THROW (ArgExc,
                       "DeepImage::compactVolumes: internal error: "
                       "published sample count mismatch at level ("
                       << lp.lx << ", " << lp.ly << ") pixel ("
                       << pp.x << ", " << pp.y << ").");
            }

            const float *zP  = zCh (pp.x, pp.y);
            const float *zbP = zbCh (pp.x, pp.y);
            const float *aP  = aCh (pp.x, pp.y);
            const float *rP  = rCh (pp.x, pp.y);
            const float *gP  = gCh (pp.x, pp.y);
            const float *bP  = bCh (pp.x, pp.y);

            vector<VSample> published;
            published.resize (publishedCount);
            for (unsigned int k = 0; k < publishedCount; ++k)
            {
                OutSample o;
                o.z  = zP[k];
                o.zb = zbP[k];
                o.a  = aP[k];
                o.r  = rP[k];
                o.g  = gP[k];
                o.b  = bP[k];
                published[k] = curveSampleFrom (o);
            }

            // Whole-pixel continuous re-comparison over the full depth
            // span of the original pixel.  This is the quantity that can
            // exceed epsilon because per-segment errors chain together.
            MaxHit globalHit;
            maxCurveDifference (pp.original,
                                published,
                                pp.original.front ().z,
                                pp.original.back ().zb,
                                globalHit);

            if (globalHit.best > overallGlobal.best)
            {
                fillErrorPoint (report.globalMaxError,
                                lp.lx, lp.ly, pp.x, pp.y, globalHit);
                overallGlobal = globalHit;
            }

            for (size_t k = 0; k < pp.segments.size (); ++k)
            {
                const SegPlan &seg = pp.segments[k];

                DeepVolumeSegmentRecord rec;
                rec.levelX = lp.lx;
                rec.levelY = lp.ly;
                rec.x = pp.x;
                rec.y = pp.y;
                rec.outputIndex = static_cast<unsigned int> (k);
                rec.originalBegin = seg.begin;
                rec.originalEnd = seg.end;
                rec.merged = seg.merged;
                rec.z = seg.out.z;
                rec.zBack = seg.out.zb;
                rec.alpha = seg.out.a;
                rec.r = seg.out.r;
                rec.g = seg.out.g;
                rec.b = seg.out.b;
                rec.localMaxError = seg.hit.best;

                fillErrorPoint (rec.localErrorPoint,
                                lp.lx, lp.ly, pp.x, pp.y, seg.hit);

                if (seg.hit.best > overallLocal.best)
                {
                    fillErrorPoint (report.localMaxError,
                                    lp.lx, lp.ly, pp.x, pp.y, seg.hit);
                    overallLocal = seg.hit;
                }

                if (seg.merged)
                    report.mergedSegmentCount += 1;

                report.segments.push_back (rec);
            }
        }
    }

    return report;
}


OPENEXR_IMF_INTERNAL_NAMESPACE_SOURCE_EXIT
