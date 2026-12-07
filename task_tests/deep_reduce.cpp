///////////////////////////////////////////////////////////////////////////
//
// task_tests/deep_reduce.cpp
//
// Acceptance / verification harness for DeepImage::compactVolumes().
//
// It contains:
//   * an independent double-precision implementation of the continuous
//     prefix-RGBA error model with analytic interior-extremum search
//     (the same specification used by the library, coded separately);
//   * exhaustive enumeration of every partition of small touching volume
//     strings, independently checking the library's minimum-segment count
//     and lexicographic end-index tie break;
//   * handcrafted cases for endpoint-pass/interior-overshoot, FLOAT
//     quantization changing feasibility, farthest-prefix greedy failure
//     (both tie-order and count), exact merges, gap/surface barriers and
//     whole-image transactionality;
//   * real deep scanline and tiled EXR round trips with sample-table,
//     color and report checks, and a CompositeDeepScanLine terminal-over
//     cross check.
//
// The four acceptance markers are printed, one per line:
//   DEPTH_REDUCTION_NORMAL_OK
//   CONTINUOUS_BOUND_OK
//   GLOBAL_MINIMUM_OK
//   DEEP_STORAGE_OK
//
///////////////////////////////////////////////////////////////////////////

#include <ImfDeepImage.h>
#include <ImfDeepVolumeCompaction.h>
#include <ImfDeepImageIO.h>
#include <ImfDeepScanLineInputFile.h>
#include <ImfCompositeDeepScanLine.h>
#include <ImfHeader.h>
#include <ImfFrameBuffer.h>
#include <ImfThreading.h>
#include <ImathBox.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace Imf;
using namespace Imath;

// ---------------------------------------------------------------------------
// Tiny test framework
// ---------------------------------------------------------------------------

static int g_checks = 0;

static void
checkImpl (bool cond, const char *expr, const char *file, int line)
{
    ++g_checks;
    if (!cond)
    {
        std::ostringstream os;
        os << "CHECK failed: " << expr << " at " << file << ":" << line;
        throw std::runtime_error (os.str ());
    }
}

#define CHECK(cond) \
    checkImpl ((cond), #cond, __FILE__, __LINE__)

static bool
nearD (double a, double b, double tol)
{
    return std::fabs (a - b) <= tol;
}

#define CHECK_NEAR(a, b, tol) CHECK(nearD ((double)(a), (double)(b), (double)(tol)))

static bool
throwsWith (std::function<void()> fn, const std::vector<std::string> &needles)
{
    try
    {
        fn ();
    }
    catch (const std::exception &e)
    {
        const std::string w = e.what ();
        for (const std::string &n : needles)
        {
            if (w.find (n) == std::string::npos)
            {
                std::cerr << "  expected exception text containing \"" << n
                          << "\" but got: " << w << "\n";
                return false;
            }
        }
        return true;
    }
    catch (...)
    {
        std::cerr << "  expected std::exception but got unknown\n";
        return false;
    }
    std::cerr << "  expected exception but none was thrown\n";
    return false;
}

static std::string
endsToString (const std::vector<int> &ends)
{
    std::ostringstream os;
    os << "(";
    for (size_t i = 0; i < ends.size (); ++i)
        os << (i ? "," : "") << ends[i];
    os << ")";
    return os.str ();
}

// Compare an end-index sequence with an expected literal.  Wrapping the
// initializer list in a function call also keeps commas inside macro
// argument parentheses for CHECK.
static bool
vecEq (const std::vector<int> &a, std::initializer_list<int> b)
{
    if (a.size () != b.size ())
        return false;
    size_t i = 0;
    for (int v : b)
    {
        if (a[i++] != v)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Sample construction and a tiny DeepImage canvas
// ---------------------------------------------------------------------------

struct V
{
    float z, zb, a, r, g, b;
};

static float
F (double x)
{
    return static_cast<float> (x);
}

static V
mkVol (double z, double zb, double a,
       double r = 0.0, double g = 0.0, double b = 0.0)
{
    V v;
    v.z = F (z);
    v.zb = F (zb);
    v.a = F (a);
    v.r = F (r);
    v.g = F (g);
    v.b = F (b);
    return v;
}

static V
mkSurf (double z, double a, double r, double g, double b)
{
    return mkVol (z, z, a, r, g, b);
}

// A perfectly uniform-density touching pair (same rate, same straight
// color): the two segments are exactly one uniform slab in the model.
static std::vector<V>
exactPair (double mark0 = 0.0, double width = 1.0,
           double alpha = 0.5, double cr = 0.25,
           double cg = 0.25, double cb = 0.25)
{
    const double m1 = mark0 + width;
    const double m2 = mark0 + 2.0 * width;
    return {
        mkVol (mark0, m1, alpha, cr, cg, cb),
        mkVol (m1, m2, alpha, cr, cg, cb)
    };
}

struct Canvas
{
    DeepImage img;

    Canvas (const Box2i &dw, LevelMode mode = ONE_LEVEL,
            LevelRoundingMode rm = ROUND_DOWN)
        : img (dw, mode, rm)
    {
        for (const char *n : {"Z", "ZBack", "A", "R", "G", "B"})
            img.insertChannel (n, FLOAT);
    }

    DeepImageLevel &level (int lx = 0, int ly = 0)
    {
        return img.level (lx, ly);
    }

    void setPixel (int x, int y, const std::vector<V> &v,
                   int lx = 0, int ly = 0)
    {
        DeepImageLevel &l = level (lx, ly);
        l.sampleCounts ().set (x, y, static_cast<unsigned int> (v.size ()));

        DeepFloatChannel &zC  = l.typedChannel<float> ("Z");
        DeepFloatChannel &zbC = l.typedChannel<float> ("ZBack");
        DeepFloatChannel &aC  = l.typedChannel<float> ("A");
        DeepFloatChannel &rC  = l.typedChannel<float> ("R");
        DeepFloatChannel &gC  = l.typedChannel<float> ("G");
        DeepFloatChannel &bC  = l.typedChannel<float> ("B");

        for (unsigned int i = 0; i < v.size (); ++i)
        {
            zC (x, y)[i]  = v[i].z;
            zbC (x, y)[i] = v[i].zb;
            aC (x, y)[i]  = v[i].a;
            rC (x, y)[i]  = v[i].r;
            gC (x, y)[i]  = v[i].g;
            bC (x, y)[i]  = v[i].b;
        }
    }

    std::vector<V> getPixel (int x, int y, int lx = 0, int ly = 0)
    {
        DeepImageLevel &l = level (lx, ly);
        const unsigned int n = l.sampleCounts () (x, y);
        const float *zP  = l.typedChannel<float> ("Z") (x, y);
        const float *zbP = l.typedChannel<float> ("ZBack") (x, y);
        const float *aP  = l.typedChannel<float> ("A") (x, y);
        const float *rP  = l.typedChannel<float> ("R") (x, y);
        const float *gP  = l.typedChannel<float> ("G") (x, y);
        const float *bP  = l.typedChannel<float> ("B") (x, y);

        std::vector<V> out (n);
        for (unsigned int i = 0; i < n; ++i)
        {
            out[i].z = zP[i];  out[i].zb = zbP[i];
            out[i].a = aP[i];  out[i].r = rP[i];
            out[i].g = gP[i];  out[i].b = bP[i];
        }
        return out;
    }
};

// ---------------------------------------------------------------------------
// Independent continuous-error reference (double precision)
// ---------------------------------------------------------------------------

struct RV
{
    double z, zb, a;
    std::array<double, 3> c;
    bool surface;
};

static RV
toRV (const V &v)
{
    RV r;
    r.z = static_cast<double> (v.z);
    r.zb = static_cast<double> (v.zb);
    r.a = static_cast<double> (v.a);
    r.c = {static_cast<double> (v.r),
           static_cast<double> (v.g),
           static_cast<double> (v.b)};
    r.surface = (v.z == v.zb);
    return r;
}

static void
refOver (double bg[4], const RV &s)
{
    const double ba = bg[0];
    bg[0] = ba + (1.0 - ba) * s.a;
    for (int k = 0; k < 3; ++k)
        bg[1 + k] = bg[1 + k] + (1.0 - ba) * s.c[k];
}

static double
refLocalAlpha (double a, double f)
{
    if (f <= 0.0) return 0.0;
    if (f >= 1.0) return a;
    if (a == 0.0) return 0.0;
    return 1.0 - std::pow (1.0 - a, f);
}

// side: 0 interior/right convention, 1 left limit, 2 right limit.
static std::array<double, 4>
refPrefix (const std::vector<RV> &s, double d, int side)
{
    std::array<double, 4> out {0.0, 0.0, 0.0, 0.0};
    for (const RV &v : s)
    {
        if (v.surface)
        {
            if (side == 1)
            {
                if (!(v.z < d)) continue;
            }
            else
            {
                if (!(v.z <= d)) continue;
            }
            double bg[4] = {out[0], out[1], out[2], out[3]};
            refOver (bg, v);
            out = {bg[0], bg[1], bg[2], bg[3]};
        }
        else if (d <= v.z)
        {
            continue;
        }
        else if (d >= v.zb)
        {
            double bg[4] = {out[0], out[1], out[2], out[3]};
            refOver (bg, v);
            out = {bg[0], bg[1], bg[2], bg[3]};
        }
        else
        {
            const double f = (d - v.z) / (v.zb - v.z);
            const double u = refLocalAlpha (v.a, f);
            double add[4] = {u, 0.0, 0.0, 0.0};
            if (v.a > 0.0)
            {
                for (int k = 0; k < 3; ++k)
                    add[1 + k] = (v.c[k] / v.a) * u;
            }
            const double ba = out[0];
            out[0] = ba + (1.0 - ba) * add[0];
            for (int k = 0; k < 3; ++k)
                out[1 + k] = out[1 + k] + (1.0 - ba) * add[1 + k];
        }
    }
    return out;
}

struct RefHit
{
    double perCh[4] = {0.0, 0.0, 0.0, 0.0};
    double best = -1.0;
    int channel = 0;
    double depth = 0.0;
    int side = 0;
};

static void
refConsider (const std::vector<RV> &a, const std::vector<RV> &b,
             double d, int side, RefHit &h)
{
    const std::array<double, 4> pa = refPrefix (a, d, side);
    const std::array<double, 4> pb = refPrefix (b, d, side);
    for (int k = 0; k < 4; ++k)
    {
        const double e = std::fabs (pa[k] - pb[k]);
        h.perCh[k] = std::max (h.perCh[k], e);
        if (e > h.best)
        {
            h.best = e;
            h.channel = k;
            h.depth = d;
            h.side = side;
        }
    }
}

//
// Analytic maximum difference between two curves over [d0,d1].
// Breakpoints are evaluated with both one-sided limits; on every open
// interval the signed difference per channel is a constant plus at most
// two exponentials, and its stationary root is solved analytically (at most
// one root per interval/channel).  This is an exact-for-the-model
// reference: no fixed density grid is used for the decision.
//
static RefHit
refMaxBetween (const std::vector<RV> &a, const std::vector<RV> &b,
               double d0, double d1)
{
    RefHit h;

    std::vector<double> bp;
    bp.push_back (d0);
    bp.push_back (d1);
    for (const RV &v : a) { bp.push_back (v.z); bp.push_back (v.zb); }
    for (const RV &v : b) { bp.push_back (v.z); bp.push_back (v.zb); }
    std::sort (bp.begin (), bp.end ());
    bp.erase (std::unique (bp.begin (), bp.end ()), bp.end ());

    for (double d : bp)
    {
        if (d < d0 || d > d1) continue;
        refConsider (a, b, d, 1 /*left*/, h);
        refConsider (a, b, d, 2 /*right*/, h);
    }

    for (size_t i = 0; i + 1 < bp.size (); ++i)
    {
        const double L = bp[i], R = bp[i + 1];
        if (!(R > L)) continue;

        // Symbolic piece for each curve: P_k(d) = base_k + amp_k*
        // exp(-rate*(d-z0)) for the unique active volume, else constant.
        auto piece = [&](const std::vector<RV> &cv) {
            std::array<double,4> base {0,0,0,0}, amp {0,0,0,0};
            double rate = 0.0, z0 = 0.0;
            double bg[4] = {0,0,0,0};
            for (const RV &v : cv)
            {
                const bool complete = v.surface ? (v.z <= L) : (v.zb <= L);
                if (complete) refOver (bg, v);
            }
            const RV *act = nullptr;
            for (const RV &v : cv)
            {
                if (!v.surface && v.z < R && v.zb > L) { act = &v; break; }
            }
            if (!act)
            {
                for (int k = 0; k < 4; ++k) base[k] = bg[k];
                return std::tuple<std::array<double,4>,std::array<double,4>,
                                  double,double> (base, amp, rate, z0);
            }
            z0 = act->z;
            rate = act->a > 0.0 ? -std::log1p (-act->a) / (act->zb - act->z)
                                : 0.0;
            const double ba = bg[0];
            for (int k = 0; k < 4; ++k)
            {
                double K = (k == 0) ? 1.0
                                    : (act->a > 0.0 ? act->c[k-1] / act->a
                                                    : 0.0);
                base[k] = bg[k] + (1.0 - ba) * K;
                amp[k]  = -(1.0 - ba) * K;
            }
            return std::tuple<std::array<double,4>,std::array<double,4>,
                              double,double> (base, amp, rate, z0);
        };

        auto pa = piece (a);
        auto pb = piece (b);
        const auto &ba_ = std::get<0> (pa);
        const auto &aa_ = std::get<1> (pa);
        const double rA = std::get<2> (pa), zA = std::get<3> (pa);
        const auto &ab_ = std::get<1> (pb);
        const double rB = std::get<2> (pb), zB = std::get<3> (pb);
        (void) ba_;

        for (int k = 0; k < 4; ++k)
        {
            const double alpha = aa_[k];
            const double beta  = -ab_[k];
            const double GA = alpha * rA * std::exp (rA * zA);
            const double GB = beta  * rB * std::exp (rB * zB);
            if (!(rA > 0.0) || !(rB > 0.0) || GA == 0.0 || GB == 0.0 ||
                ((GA > 0.0) == (GB > 0.0)) || rA == rB)
                continue;
            const double ratio = -GB / GA;
            if (!(ratio > 0.0)) continue;
            const double dStar = std::log (ratio) / (rB - rA);
            if (std::isfinite (dStar) && dStar > L && dStar < R)
                refConsider (a, b, dStar, 0 /*interior*/, h);
        }
    }

    return h;
}


// Build the float-rounded candidate for original chain indices [a,b].
// Returns false when the candidate alpha converts to exactly 1.0f.
static bool
refCandidate (const std::vector<V> &chain, int a, int b, RV &cand,
              double *termAlphaOut = nullptr)
{
    double term[4] = {0.0, 0.0, 0.0, 0.0};
    for (int i = a; i <= b; ++i)
    {
        RV rv = toRV (chain[i]);
        refOver (term, rv);
    }

    const float ca = F (term[0]);
    const float cr = F (term[1]);
    const float cg = F (term[2]);
    const float cb = F (term[3]);

    if (termAlphaOut) *termAlphaOut = term[0];

    cand.z = static_cast<double> (chain[a].z);
    cand.zb = static_cast<double> (chain[b].zb);
    cand.a = static_cast<double> (ca);
    cand.c = {static_cast<double> (cr),
              static_cast<double> (cg),
              static_cast<double> (cb)};
    cand.surface = false;

    return ca != 1.0f;
}

static bool
refGroupLegal (const std::vector<V> &chain, int a, int b, double eps,
               RefHit *hitOut = nullptr, RV *candOut = nullptr)
{
    RV cand;
    if (!refCandidate (chain, a, b, cand))
        return false;  // float alpha -> 1 gate
    if (candOut) *candOut = cand;

    std::vector<RV> sub;
    sub.reserve (static_cast<size_t> (b - a + 1));
    for (int i = a; i <= b; ++i)
        sub.push_back (toRV (chain[i]));

    RefHit h = refMaxBetween (sub, std::vector<RV> {cand},
                              cand.z, cand.zb);
    if (hitOut) *hitOut = h;

    for (int k = 0; k < 4; ++k)
        if (h.perCh[k] > eps)
            return false;
    return true;
}

// Exhaustive enumeration of every partition of a touching volume string.
// Returns the lexicographically smallest end-index sequence among the
// partitions with the minimum number of groups.
static std::vector<int>
bruteOptimumEnds (const std::vector<V> &chain, double eps)
{
    const int n = static_cast<int> (chain.size ());
    std::vector<int> bestEnds;
    int bestCount = n + 1;

    const int masks = 1 << (n - 1);
    for (int mask = 0; mask < masks; ++mask)
    {
        std::vector<int> ends;
        std::vector<std::pair<int,int>> groups;
        int start = 0;
        for (int i = 0; i < n - 1; ++i)
        {
            if (mask & (1 << i))
            {
                ends.push_back (i);
                groups.emplace_back (start, i);
                start = i + 1;
            }
        }
        ends.push_back (n - 1);
        groups.emplace_back (start, n - 1);

        bool ok = true;
        for (auto &g : groups)
        {
            if (!refGroupLegal (chain, g.first, g.second, eps))
            {
                ok = false;
                break;
            }
        }
        if (!ok) continue;

        const int count = static_cast<int> (ends.size ());
        if (count < bestCount ||
            (count == bestCount && ends < bestEnds))
        {
            bestCount = count;
            bestEnds = ends;
        }
    }
    return bestEnds;
}

// Farthest-legal-prefix greedy (scans to the farthest legal endpoint at
// each step), used to demonstrate that it does not guarantee the required
// optimum / tie order.
static std::vector<int>
greedyEnds (const std::vector<V> &chain, double eps)
{
    const int n = static_cast<int> (chain.size ());
    std::vector<int> ends;
    int a = 0;
    while (a < n)
    {
        int chosen = a;
        for (int b = a; b < n; ++b)
        {
            if (refGroupLegal (chain, a, b, eps))
                chosen = b;
        }
        ends.push_back (chosen);
        a = chosen + 1;
    }
    return ends;
}

// Channel name helper for oracle/report comparison.
static const char *
RGBA_NAME (int k)
{
    static const char *names[4] = {"A", "R", "G", "B"};
    return names[k];
}

// Extract the library's chosen end-index sequence for one pixel from a
// compaction report, preserving report (output) order.
static std::vector<int>
libEndsOrdered (const DeepVolumeCompactionReport &rep,
                int lx, int ly, int x, int y)
{
    std::vector<int> ends;
    for (const DeepVolumeSegmentRecord &s : rep.segments)
    {
        if (s.levelX == lx && s.levelY == ly && s.x == x && s.y == y)
            ends.push_back (static_cast<int> (s.originalEnd));
    }
    return ends;
}

static const DeepVolumeSegmentRecord *
findRecord (const DeepVolumeCompactionReport &rep,
            int lx, int ly, int x, int y, unsigned outputIndex)
{
    for (const DeepVolumeSegmentRecord &s : rep.segments)
    {
        if (s.levelX == lx && s.levelY == ly && s.x == x && s.y == y &&
            s.outputIndex == outputIndex)
            return &s;
    }
    return nullptr;
}

// Snapshot of every sample count and channel value of an image, for the
// transactionality test.
struct PixelSnap
{
    unsigned int count;
    std::vector<float> z, zb, a, r, g, b;
};
struct LevelSnap
{
    int lx, ly;
    Box2i dw;
    std::vector<PixelSnap> px;
};

static std::vector<LevelSnap>
snapshotImage (DeepImage &img)
{
    std::vector<LevelSnap> out;
    std::vector<std::pair<int,int>> levels;
    if (img.levelMode () == ONE_LEVEL)
        levels.push_back ({0, 0});
    else if (img.levelMode () == MIPMAP_LEVELS)
        for (int l = 0; l < img.numLevels (); ++l)
            levels.push_back ({l, l});
    else
        for (int ly = 0; ly < img.numYLevels (); ++ly)
            for (int lx = 0; lx < img.numXLevels (); ++lx)
                levels.push_back ({lx, ly});

    for (auto &lc : levels)
    {
        DeepImageLevel &l = img.level (lc.first, lc.second);
        LevelSnap ls;
        ls.lx = lc.first;
        ls.ly = lc.second;
        ls.dw = l.dataWindow ();
        for (int y = ls.dw.min.y; y <= ls.dw.max.y; ++y)
        {
            for (int x = ls.dw.min.x; x <= ls.dw.max.x; ++x)
            {
                PixelSnap ps;
                ps.count = l.sampleCounts () (x, y);
                ps.z.assign (l.typedChannel<float> ("Z") (x, y),
                             l.typedChannel<float> ("Z") (x, y) + ps.count);
                ps.zb.assign (l.typedChannel<float> ("ZBack") (x, y),
                              l.typedChannel<float> ("ZBack") (x, y) + ps.count);
                ps.a.assign (l.typedChannel<float> ("A") (x, y),
                             l.typedChannel<float> ("A") (x, y) + ps.count);
                ps.r.assign (l.typedChannel<float> ("R") (x, y),
                             l.typedChannel<float> ("R") (x, y) + ps.count);
                ps.g.assign (l.typedChannel<float> ("G") (x, y),
                             l.typedChannel<float> ("G") (x, y) + ps.count);
                ps.b.assign (l.typedChannel<float> ("B") (x, y),
                             l.typedChannel<float> ("B") (x, y) + ps.count);
                ls.px.push_back (ps);
            }
        }
        out.push_back (ls);
    }
    return out;
}

static bool
snapshotsEqual (const std::vector<LevelSnap> &a,
                const std::vector<LevelSnap> &b)
{
    if (a.size () != b.size ()) return false;
    for (size_t i = 0; i < a.size (); ++i)
    {
        if (a[i].lx != b[i].lx || a[i].ly != b[i].ly ||
            a[i].dw != b[i].dw || a[i].px.size () != b[i].px.size ())
            return false;
        for (size_t j = 0; j < a[i].px.size (); ++j)
        {
            const PixelSnap &p = a[i].px[j];
            const PixelSnap &q = b[i].px[j];
            if (p.count != q.count ||
                p.z != q.z || p.zb != q.zb || p.a != q.a ||
                p.r != q.r || p.g != q.g || p.b != q.b)
                return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Section 1: normal operation, layout preservation, validation,
// transactionality and all level modes.
// ---------------------------------------------------------------------------

static void
testNormal ()
{
    std::cout << "[normal] rich offset ONE_LEVEL image\n";

    const Box2i dw (V2i (10, 20), V2i (13, 22));
    Canvas c (dw);

    // (11,20): four perfectly uniform touching segments -> exact 4->1.
    {
        std::vector<V> chain;
        const double marks[5] = {0, 1, 2, 3, 4};
        for (int i = 0; i < 4; ++i)
            chain.push_back (mkVol (marks[i], marks[i+1], 0.5,
                                    0.25, 0.125, 0.0625));
        c.setPixel (11, 20, chain);
    }

    // (12,20): volume, touching surface barrier at z=1, gap, volume.
    {
        std::vector<V> chain = {
            mkVol (0.0, 1.0, 0.5, 0.25, 0.0, 0.0),
            mkSurf (1.0, 1.0, 1.0, 0.0, 0.0),
            mkVol (3.0, 4.0, 0.5, 0.0, 0.25, 0.0)
        };
        c.setPixel (12, 20, chain);
    }

    // (10,21): dense-front / sparse-back pair (large interior error).
    c.setPixel (10, 21, {
        mkVol (0.0, 1.0, 0.9, 0.0, 0.0, 0.0),
        mkVol (1.0, 2.0, 0.1, 0.0, 0.0, 0.0)
    });

    // (11,21): three zero-alpha touching segments -> exact transparent merge.
    c.setPixel (11, 21, {
        mkVol (0.0, 1.0, 0.0, 0.0, 0.0, 0.0),
        mkVol (1.0, 2.0, 0.0, 0.0, 0.0, 0.0),
        mkVol (2.0, 3.0, 0.0, 0.0, 0.0, 0.0)
    });

    // (13,21): single ordinary volume.
    c.setPixel (13, 21, {mkVol (2.0, 5.0, 0.3, 0.1, 0.1, 0.1)});

    // (10,22): opaque-ish colored surface.
    c.setPixel (10, 22, {mkSurf (5.0, 1.0, 0.8, 0.2, 0.1)});

    // (10,20), (13,20), (12,21), (12,22),(11,22),(13,22) stay empty.

    const double EPS = 0.30;
    DeepVolumeCompactionReport rep = c.img.compactVolumes (EPS);

    CHECK (rep.epsilon == EPS);
    CHECK (rep.originalSampleCount == 14);
    CHECK (rep.outputSampleCount == 8);
    CHECK (rep.segments.size () == rep.outputSampleCount);
    CHECK (rep.mergedSegmentCount == 3);
    CHECK (rep.samplesRemoved () == 6);
    CHECK (rep.levels.size () == 1);
    CHECK (rep.levels[0].originalSampleCount == 14);
    CHECK (rep.levels[0].outputSampleCount == 8);
    CHECK (rep.levels[0].pixelCount == 12);
    CHECK (rep.levels[0].nonEmptyPixelCount == 6);
    CHECK (rep.levels[0].dataWindowMinX == 10);
    CHECK (rep.levels[0].dataWindowMinY == 20);
    CHECK (rep.levels[0].dataWindowMaxX == 13);
    CHECK (rep.levels[0].dataWindowMaxY == 22);

    // Layout / mode / rounding / channel attributes preserved.
    CHECK (c.img.dataWindow () == dw);
    CHECK (c.img.levelMode () == ONE_LEVEL);
    CHECK (c.img.levelRoundingMode () == ROUND_DOWN);
    {
        DeepImageLevel &l = c.img.level ();
        int nch = 0;
        for (DeepImageLevel::Iterator it = l.begin (); it != l.end (); ++it)
        {
            ++nch;
            DeepImageChannel &ch = it.channel ();
            CHECK (ch.pixelType () == FLOAT);
            CHECK (ch.xSampling () == 1);
            CHECK (ch.ySampling () == 1);
        }
        CHECK (nch == 6);
        for (const char *n : {"Z", "ZBack", "A", "R", "G", "B"})
            CHECK (l.findChannel (n) != nullptr);
    }

    // Exact 4-chain -> one segment covering original [0,3].
    {
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 11, 20, 0);
        CHECK (s != nullptr);
        CHECK (s->merged);
        CHECK (s->originalBegin == 0 && s->originalEnd == 3);
        CHECK (s->z == F (0.0f));
        CHECK (s->zBack == F (4.0f));
        CHECK_NEAR (s->alpha, 0.9375f, 1e-7f);
        CHECK_NEAR (s->r, 0.46875f, 1e-7f);
        CHECK_NEAR (s->g, 0.234375f, 1e-7f);
        CHECK_NEAR (s->b, 0.1171875f, 1e-7f);
        CHECK (s->localMaxError < 1e-9);

        std::vector<V> got = c.getPixel (11, 20);
        CHECK (got.size () == 1);
        CHECK (got[0].z == s->z && got[0].zb == s->zBack);
        CHECK (got[0].a == s->alpha && got[0].r == s->r);
        CHECK (got[0].g == s->g && got[0].b == s->b);
        CHECK (c.level ().sampleCounts () (11, 20) == 1);
    }

    // Barrier pixel: three preserved samples with exact original values.
    {
        std::vector<int> ends = libEndsOrdered (rep, 0, 0, 12, 20);
        CHECK (vecEq (ends, {0, 1, 2}));
        std::vector<V> got = c.getPixel (12, 20);
        CHECK (got.size () == 3);
        CHECK (got[0].z == F (0.0f) && got[0].zb == F (1.0f));
        CHECK (got[1].z == F (1.0f) && got[1].zb == F (1.0f) &&
               got[1].a == 1.0f && got[1].r == 1.0f);
        CHECK (got[2].z == F (3.0f) && got[2].zb == F (4.0f));
        const DeepVolumeSegmentRecord *s1 = findRecord (rep, 0, 0, 12, 20, 1);
        CHECK (s1 != nullptr && !s1->merged && s1->originalBegin == 1 &&
               s1->originalEnd == 1);
    }

    // C1 pair merged at eps .3; report local max is the known interior peak.
    {
        std::vector<int> ends = libEndsOrdered (rep, 0, 0, 10, 21);
        CHECK (ends == std::vector<int> {1});
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 10, 21, 0);
        CHECK (s != nullptr && s->merged &&
               s->originalBegin == 0 && s->originalEnd == 1);

        std::vector<V> chain = {
            mkVol (0.0, 1.0, 0.9), mkVol (1.0, 2.0, 0.1)};
        RV cand;
        RefHit h;
        CHECK (refCandidate (chain, 0, 1, cand));
        std::vector<RV> sub = {toRV (chain[0]), toRV (chain[1])};
        RefHit ref = refMaxBetween (sub, std::vector<RV> {cand},
                                    cand.z, cand.zb);
        CHECK_NEAR (s->localMaxError, ref.best, 1e-10);
        CHECK_NEAR (s->localErrorPoint.depth, ref.depth, 1e-8);
        CHECK (s->localErrorPoint.channel == "A");
        CHECK (s->localErrorPoint.side == DEEP_VOLUME_ERROR_INTERIOR);
        CHECK (ref.best > 0.20 && ref.best < 0.25);
        CHECK_NEAR (ref.depth, 0.590204365, 1e-6);
    }

    // Zero-alpha run -> one zero sample.
    {
        std::vector<int> ends = libEndsOrdered (rep, 0, 0, 11, 21);
        CHECK (ends == std::vector<int> {2});
        std::vector<V> got = c.getPixel (11, 21);
        CHECK (got.size () == 1);
        CHECK (got[0].a == 0.0f && got[0].r == 0.0f &&
               got[0].g == 0.0f && got[0].b == 0.0f);
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 11, 21, 0);
        CHECK (s != nullptr && s->alpha == 0.0f && s->localMaxError == 0.0);
    }

    // Singleton volume and surface preserved.
    CHECK (libEndsOrdered (rep, 0, 0, 13, 21) == std::vector<int> {0});
    CHECK (libEndsOrdered (rep, 0, 0, 10, 22) == std::vector<int> {0});
    CHECK (c.getPixel (10, 22)[0].a == 1.0f);

    // Aggregate local max location is the C1 interior peak at (10,21).
    CHECK (rep.localMaxError.error > 0.20);
    CHECK (rep.localMaxError.levelX == 0 && rep.localMaxError.levelY == 0);
    CHECK (rep.localMaxError.x == 10 && rep.localMaxError.y == 21);
    CHECK (rep.localMaxError.channel == "A");
    CHECK_NEAR (rep.localMaxError.depth, 0.590204365, 1e-6);

    // Global report is independently recomputed from published storage and
    // matches the test oracle for the whole pixel set (max over pixels).
    {
        RefHit globalRef;
        // Recompute per pixel with the oracle and take the global argmax.
        const std::map<std::pair<int,int>, std::vector<V>> layout = {
            {{11,20}, {mkVol(0,1,.5,.25,.125,.0625),
                       mkVol(1,2,.5,.25,.125,.0625),
                       mkVol(2,3,.5,.25,.125,.0625),
                       mkVol(3,4,.5,.25,.125,.0625)}},
            {{12,20}, {mkVol(0,1,.5,.25,0,0), mkSurf(1,1,1,0,0),
                       mkVol(3,4,.5,0,.25,0)}},
            {{10,21}, {mkVol(0,1,.9), mkVol(1,2,.1)}},
            {{11,21}, {mkVol(0,1,0), mkVol(1,2,0), mkVol(2,3,0)}},
            {{13,21}, {mkVol(2,5,.3,.1,.1,.1)}},
            {{10,22}, {mkSurf(5,1,.8,.2,.1)}}
        };
        for (auto &kv : layout)
        {
            const int x = kv.first.first, y = kv.first.second;
            std::vector<RV> orig;
            for (const V &v : kv.second) orig.push_back (toRV (v));
            std::vector<V> pubV = c.getPixel (x, y);
            std::vector<RV> pub;
            for (const V &v : pubV) pub.push_back (toRV (v));
            RefHit h = refMaxBetween (orig, pub, orig.front ().z,
                                      orig.back ().zb);
            if (h.best > globalRef.best) globalRef = h;
        }
        CHECK_NEAR (rep.globalMaxError.error, globalRef.best, 1e-9);
        CHECK (rep.globalMaxError.channel ==
               std::string (RGBA_NAME (globalRef.channel)));
        CHECK_NEAR (rep.globalMaxError.depth, globalRef.depth, 1e-7);
        CHECK (rep.globalMaxError.side == globalRef.side);
    }

    // Empty image compaction is a no-op success.
    {
        Canvas empty (Box2i (V2i (0, 0), V2i (3, 3)));
        DeepVolumeCompactionReport er = empty.img.compactVolumes (0.0);
        CHECK (er.originalSampleCount == 0);
        CHECK (er.outputSampleCount == 0);
        CHECK (er.segments.empty ());
    }

    // epsilon validation.
    {
        Canvas v (dw);
        CHECK (throwsWith ([&] { v.img.compactVolumes (-0.1); },
                           {"finite non-negative", "epsilon"}));
        CHECK (throwsWith ([&] { v.img.compactVolumes (
                                      std::numeric_limits<double>::quiet_NaN ()); },
                           {"finite non-negative"}));
        CHECK (throwsWith ([&] { v.img.compactVolumes (
                                      std::numeric_limits<double>::infinity ()); },
                           {"finite non-negative"}));
    }

    // Channel layout validation: missing / extra / wrong type / sampling.
    {
        DeepImage miss (Box2i (V2i (0, 0), V2i (1, 1)));
        for (const char *n : {"Z", "ZBack", "A", "R", "G"})
            miss.insertChannel (n, FLOAT);
        CHECK (throwsWith ([&] { miss.compactVolumes (0.1); },
                          {"level (0, 0)", "B", "missing"}));

        DeepImage extra (Box2i (V2i (0, 0), V2i (1, 1)));
        for (const char *n : {"Z", "ZBack", "A", "R", "G", "B"})
            extra.insertChannel (n, FLOAT);
        extra.insertChannel ("X", FLOAT);
        CHECK (throwsWith ([&] { extra.compactVolumes (0.1); },
                           {"level (0, 0)", "X", "unexpected extra"}));

        DeepImage wrongType (Box2i (V2i (0, 0), V2i (1, 1)));
        wrongType.insertChannel ("Z", HALF);
        for (const char *n : {"ZBack", "A", "R", "G", "B"})
            wrongType.insertChannel (n, FLOAT);
        CHECK (throwsWith ([&] { wrongType.compactVolumes (0.1); },
                          {"level (0, 0)", "\"Z\"", "FLOAT"}));

        DeepImage wrongSamp (Box2i (V2i (0, 0), V2i (1, 1)));
        for (const char *n : {"Z", "ZBack", "A", "G", "B"})
            wrongSamp.insertChannel (n, FLOAT);
        wrongSamp.insertChannel ("R", FLOAT, 2, 1);
        CHECK (throwsWith ([&] { wrongSamp.compactVolumes (0.1); },
                          {"level (0, 0)", "\"R\"", "sampling"}));
    }

    // Invalid pixel data with locatable level/pixel/sample messages.
    const Box2i off (V2i (7, 9), V2i (9, 11));
    auto badCase = [&](const std::vector<V> &px,
                       std::vector<std::string> needles) {
        Canvas bc (off);
        bc.setPixel (7, 9, px);
        CHECK (throwsWith ([&] { bc.img.compactVolumes (0.1); }, needles));
    };

    {
        V nanA = mkVol (0.0, 1.0, 0.5);
        nanA.a = F (std::numeric_limits<float>::quiet_NaN ());
        badCase ({nanA}, {"level (0, 0)", "pixel (7, 9)", "sample 0",
                          "non-finite"});
    }
    badCase ({mkVol (-1.0, 1.0, 0.5)},
             {"pixel (7, 9)", "sample 0", "Z < 0"});
    badCase ({mkVol (2.0, 1.0, 0.5)},
             {"sample 0", "ZBack < Z"});
    badCase ({mkVol (0.0, 1.0, 1.0)},
             {"sample 0", "A < 1"});
    badCase ({mkVol (0.0, 1.0, 1.5)},
             {"sample 0", "outside [0, 1]"});
    badCase ({mkVol (0.0, 1.0, 0.5, 0.8, 0.0, 0.0)},
             {"sample 0", "outside [0, A]"});
    badCase ({mkVol (0.0, 2.0, 0.5), mkVol (1.0, 3.0, 0.5)},
             {"pixel (7, 9)", "sample 1", "overlaps"});
    badCase ({mkVol (2.0, 3.0, 0.5), mkVol (1.0, 2.5, 0.5)},
             {"sample 1", "strictly greater"});

    // Transactionality: a bad pixel in the LAST ripmap level must leave the
    // whole image (including an earlier mergeable level) byte-for-byte
    // unchanged.
    {
        Canvas rip (Box2i (V2i (0, 0), V2i (5, 3)), RIPMAP_LEVELS,
                   ROUND_DOWN);
        // Early level (0,0): exact mergeable pair at (0,0).
        rip.setPixel (0, 0, exactPair (0.0, 1.0, 0.5), 0, 0);
        // A normal pixel on level (1,0).
        rip.setPixel (0, 0, {mkVol (0.0, 1.0, 0.4)}, 1, 0);
        // Last iterated level (2,2) is 1x1: put an illegal volume A=1.
        rip.setPixel (0, 0, {mkVol (0.0, 1.0, 1.0)}, 2, 2);

        std::vector<LevelSnap> before = snapshotImage (rip.img);
        const Box2i dwBefore = rip.img.dataWindow ();
        const LevelMode modeBefore = rip.img.levelMode ();
        const LevelRoundingMode rmBefore = rip.img.levelRoundingMode ();

        CHECK (throwsWith ([&] { rip.img.compactVolumes (0.1); },
                          {"level (2, 2)", "pixel (0, 0)", "sample 0"}));

        std::vector<LevelSnap> after = snapshotImage (rip.img);
        CHECK (snapshotsEqual (before, after));
        CHECK (rip.img.dataWindow () == dwBefore);
        CHECK (rip.img.levelMode () == modeBefore);
        CHECK (rip.img.levelRoundingMode () == rmBefore);
        // The early mergeable pair is still 2 samples.
        CHECK (rip.getPixel (0, 0, 0, 0).size () == 2);
        CHECK (rip.getPixel (0, 0, 2, 2).size () == 1);
    }

    // All three level modes are covered with real reductions on every
    // valid level.
    {
        Canvas mip (Box2i (V2i (0, 0), V2i (4, 4)), MIPMAP_LEVELS,
                    ROUND_DOWN);
        for (int l = 0; l < mip.img.numLevels (); ++l)
            mip.setPixel (0, 0, exactPair (0.0, 1.0, 0.5), l, l);
        DeepVolumeCompactionReport mr = mip.img.compactVolumes (1e-9);
        CHECK (mr.levels.size () == 3);
        CHECK (mr.originalSampleCount == 6);
        CHECK (mr.outputSampleCount == 3);
        for (const DeepVolumeLevelReport &lr : mr.levels)
            CHECK (lr.outputSampleCount == 1 && lr.originalSampleCount == 2);
        for (int l = 0; l < mip.img.numLevels (); ++l)
            CHECK (mip.getPixel (0, 0, l, l).size () == 1);
    }
    {
        Canvas mup (Box2i (V2i (0, 0), V2i (4, 4)), MIPMAP_LEVELS,
                    ROUND_UP);
        for (int l = 0; l < mup.img.numLevels (); ++l)
            mup.setPixel (0, 0, exactPair (0.0, 1.0, 0.5), l, l);
        DeepVolumeCompactionReport mr = mup.img.compactVolumes (1e-9);
        CHECK (mr.levels.size () == 4);  // 5 -> 5,3,2,1 with ROUND_UP
        CHECK (mr.outputSampleCount == 4);
    }
    {
        Canvas rip (Box2i (V2i (0, 0), V2i (5, 3)), RIPMAP_LEVELS,
                    ROUND_DOWN);
        int expectedLevels = rip.img.numXLevels () * rip.img.numYLevels ();
        CHECK (expectedLevels == 9);
        for (int ly = 0; ly < rip.img.numYLevels (); ++ly)
            for (int lx = 0; lx < rip.img.numXLevels (); ++lx)
                rip.setPixel (0, 0, exactPair (0.0, 1.0, 0.5), lx, ly);
        DeepVolumeCompactionReport rr = rip.img.compactVolumes (1e-9);
        CHECK (rr.levels.size () == 9);
        CHECK (rr.originalSampleCount == 18);
        CHECK (rr.outputSampleCount == 9);
        for (int ly = 0; ly < rip.img.numYLevels (); ++ly)
            for (int lx = 0; lx < rip.img.numXLevels (); ++lx)
                CHECK (rip.getPixel (0, 0, lx, ly).size () == 1);
    }

    std::cout << "DEPTH_REDUCTION_NORMAL_OK\n"
              << "  (section cumulative checks=" << g_checks << ")\n";
}

// ---------------------------------------------------------------------------
// Section 2: continuous-error reference checks and the specific numerical
// traps the implementation must handle.
// ---------------------------------------------------------------------------

static void
testContinuous ()
{
    std::cout << "[continuous] analytic bounds and numerical edge cases\n";

    // --- C1: endpoints pass but the interior peak exceeds epsilon. ------
    const std::vector<V> c1 = {
        mkVol (0.0, 1.0, 0.9),
        mkVol (1.0, 2.0, 0.1)
    };

    RV c1Cand;
    RefHit c1Ref;
    CHECK (refCandidate (c1, 0, 1, c1Cand));
    {
        std::vector<RV> sub = {toRV (c1[0]), toRV (c1[1])};
        c1Ref = refMaxBetween (sub, std::vector<RV> {c1Cand},
                               c1Cand.z, c1Cand.zb);
    }
    std::cout << "  C1 analytic maxErr=" << c1Ref.best
              << " at d=" << c1Ref.depth << " ch=" << RGBA_NAME (c1Ref.channel)
              << " side=" << c1Ref.side << "\n";
    CHECK (c1Ref.best > 0.23 && c1Ref.best < 0.24);
    CHECK_NEAR (c1Ref.depth, 0.590204365, 1e-5);
    CHECK (c1Ref.channel == 0);

    // The MERGED INTERVAL endpoints (d=Z[begin]=0 and d=ZBack[end]=2)
    // match to float quantization; the internal original boundary d=1 is
    // not an endpoint of the candidate span and already shows a large
    // deviation (the true peak is the analytic interior root at .5902).
    for (double d : {0.0, 2.0})
    {
        RefHit eh;
        std::vector<RV> sub = {toRV (c1[0]), toRV (c1[1])};
        refConsider (sub, std::vector<RV> {c1Cand}, d, 1, eh);
        refConsider (sub, std::vector<RV> {c1Cand}, d, 2, eh);
        CHECK (eh.best < 1e-5);
    }
    {
        RefHit mid;
        std::vector<RV> sub = {toRV (c1[0]), toRV (c1[1])};
        refConsider (sub, std::vector<RV> {c1Cand}, 1.0, 1, mid);
        refConsider (sub, std::vector<RV> {c1Cand}, 1.0, 2, mid);
        CHECK (mid.best > 0.15);  // internal original Z/ZBack point misses
                                  // nothing here, but endpoint-only checks
                                  // would still be insufficient in general
    }

    // Independent fine-grid cross check of the analytic peak (a dense
    // scan is used only as a cross-check, never as the decision method).
    {
        double gridMax = 0.0, gridD = 0.0;
        const int N = 200001;
        std::vector<RV> sub = {toRV (c1[0]), toRV (c1[1])};
        for (int i = 0; i <= N; ++i)
        {
            const double d = 2.0 * i / N;
            std::array<double,4> pa = refPrefix (sub, d, 0);
            std::array<double,4> pb = refPrefix (std::vector<RV> {c1Cand},
                                                 d, 0);
            for (int k = 0; k < 4; ++k)
            {
                const double e = std::fabs (pa[k] - pb[k]);
                if (e > gridMax) { gridMax = e; gridD = d; }
            }
        }
        CHECK_NEAR (gridMax, c1Ref.best, 2e-6);
        CHECK_NEAR (gridD, c1Ref.depth, 2e-3);
        std::cout << "  C1 fine-grid cross max=" << gridMax
                  << " at d=" << gridD << "\n";
    }

    // eps=0.05: the big merge is illegal -> two singleton outputs.
    {
        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, c1);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (0.05);
        CHECK (vecEq (libEndsOrdered (rep, 0, 0, 0, 0), {0, 1}));
        CHECK (rep.outputSampleCount == 2);
    }

    // eps=0.30: the merge is accepted and the report's located error matches
    // the independent analytic reference to tight tolerance.
    {
        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, c1);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (0.30);
        CHECK (libEndsOrdered (rep, 0, 0, 0, 0) == std::vector<int> {1});
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 0, 0, 0);
        CHECK (s != nullptr && s->merged);
        CHECK_NEAR (s->localMaxError, c1Ref.best, 1e-10);
        CHECK_NEAR (s->localErrorPoint.depth, c1Ref.depth, 1e-8);
        CHECK (s->localErrorPoint.channel == "A");
        CHECK (s->localErrorPoint.side == DEEP_VOLUME_ERROR_INTERIOR);
        // Stored candidate is the float-rounded terminal.
        CHECK_NEAR (s->alpha, c1Cand.a, 0.0);
    }

    // --- C2: FLOAT quantization changes feasibility via alpha -> 1. ------
    const float amax = F (0.99999994);  // largest FLOAT strictly below 1
    const std::vector<V> c2 = {
        mkVol (0.0, 1.0, static_cast<double> (amax)),
        mkVol (1.0, 2.0, static_cast<double> (amax))
    };
    {
        RV cand;
        double termA = 0.0;
        const bool gate = refCandidate (c2, 0, 1, cand, &termA);
        CHECK (!gate);  // float candidate alpha is exactly 1.0f
        CHECK (cand.a == 1.0);
        CHECK (termA < 1.0 && termA > 0.9999999);
        std::cout << "  C2 double terminal A=" << termA
                  << " rounds to FLOAT 1.0 -> merge unavailable\n";

        // A double-only candidate would be essentially exact:
        double term[4] = {0,0,0,0};
        for (const V &v : c2) refOver (term, toRV (v));
        RV dblCand;
        dblCand.z = 0.0; dblCand.zb = 2.0; dblCand.a = term[0];
        dblCand.c = {term[1], term[2], term[3]}; dblCand.surface = false;
        std::vector<RV> sub = {toRV (c2[0]), toRV (c2[1])};
        RefHit dblRef = refMaxBetween (sub, std::vector<RV> {dblCand}, 0, 2);
        CHECK (dblRef.best < 1e-6);  // double candidate passes eps=1e-6

        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, c2);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (1e-6);
        CHECK (vecEq (libEndsOrdered (rep, 0, 0, 0, 0), {0, 1}));
        CHECK (rep.outputSampleCount == 2);
    }

    // --- C3: an actually exact merge (uniform density chain). ------------
    {
        std::vector<V> exact;
        const double m[5] = {0, 1, 2, 3, 4};
        for (int i = 0; i < 4; ++i)
            exact.push_back (mkVol (m[i], m[i+1], 0.5,
                                    0.25, 0.125, 0.0625));
        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, exact);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (1e-9);
        CHECK (libEndsOrdered (rep, 0, 0, 0, 0) == std::vector<int> {3});
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 0, 0, 0);
        CHECK (s != nullptr && s->merged);
        CHECK (s->localMaxError < 1e-10);

        RV cand;
        CHECK (refCandidate (exact, 0, 3, cand));
        std::vector<RV> sub;
        for (const V &v : exact) sub.push_back (toRV (v));
        RefHit ref = refMaxBetween (sub, std::vector<RV> {cand}, 0, 4);
        CHECK_NEAR (s->localMaxError, ref.best, 1e-12);

        // epsilon == 0 must be accepted and produce a valid result.  At
        // exactly zero the decision is governed by roundoff-level model
        // evaluation, so compare against the independent oracle rather
        // than hard-coding the partition; singleton groups are always
        // exact and therefore always available.
        Canvas c0 (Box2i (V2i (0, 0), V2i (0, 0)));
        c0.setPixel (0, 0, exact);
        DeepVolumeCompactionReport r0 = c0.img.compactVolumes (0.0);
        std::vector<int> brute0 = bruteOptimumEnds (exact, 0.0);
        std::vector<int> lib0 = libEndsOrdered (r0, 0, 0, 0, 0);
        std::cout << "  exact chain eps=0 brute=" << endsToString (brute0)
                  << " library=" << endsToString (lib0) << "\n";
        CHECK (r0.outputSampleCount >= 1 && r0.outputSampleCount <= 4);
        CHECK (lib0 == brute0);
        // The result remains a valid, re-compactable DeepImage.
        DeepVolumeCompactionReport r0b = c0.img.compactVolumes (0.0);
        CHECK (r0b.outputSampleCount <= r0.outputSampleCount);
    }

    // --- C4: lexicographic tie break / farthest greedy failure. ---------
    // A=[0.1,0.25,0.25], integer widths, eps=0.1:
    //   optimum minimum count is 2; the two legal 2-group partitions have
    //   end sequences (0,2) = [0]|[1,2] (lex smallest) and
    //   (1,2) = [0,1]|[2] (farthest-prefix greedy).
    {
        const std::vector<V> tie = {
            mkVol (0.0, 1.0, 0.1),
            mkVol (1.0, 2.0, 0.25),
            mkVol (2.0, 3.0, 0.25)
        };
        const double eps = 0.1;
        std::vector<int> brute = bruteOptimumEnds (tie, eps);
        std::vector<int> greedy = greedyEnds (tie, eps);
        std::cout << "  tie chain brute=" << endsToString (brute)
                  << " greedy=" << endsToString (greedy) << "\n";
        CHECK (vecEq (brute, {0, 2}));
        CHECK (vecEq (greedy, {1, 2}));
        CHECK (brute != greedy);

        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, tie);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (eps);
        std::vector<int> lib = libEndsOrdered (rep, 0, 0, 0, 0);
        std::cout << "  tie chain library=" << endsToString (lib) << "\n";
        CHECK (vecEq (lib, {0, 2}));
        // The merged tail group [1,2] error must match the oracle.
        const DeepVolumeSegmentRecord *s = findRecord (rep, 0, 0, 0, 0, 1);
        CHECK (s != nullptr && s->merged && s->originalBegin == 1 &&
               s->originalEnd == 2);
        RefHit h;
        RV cand;
        CHECK (refGroupLegal (tie, 1, 2, eps, &h, &cand));
        CHECK_NEAR (s->localMaxError, h.best, 1e-10);
    }

    // --- C5: genuine greedy COUNT failure (colored 5-string, eps=.4). ---
    // Optimum 2 groups ends (0,4): keep s0 alone, merge [1..4].
    // Farthest-prefix greedy commits to [0,1] then needs [2,3],[4]
    // -> 3 groups ends (1,3,4).  Margins are comfortable (verified with an
    // independent prototype: [1..4] maxErr ~0.332 < .4; [0..2] ~0.473>.4).
    {
        const std::vector<V> ug = {
            mkVol (0.0, 0.5, 0.65, 0.325, 0.4875, 0.65),
            mkVol (0.5, 0.75, 0.35, 0.0, 0.0, 0.0),
            mkVol (0.75, 3.75, 0.35,
                   0.2539390027523041, 0.049816809594631195,
                   0.09672084450721741),
            mkVol (3.75, 4.75, 0.5, 0.5, 0.5, 0.5),
            mkVol (4.75, 7.75, 0.9, 0.9, 0.9, 0.9)
        };
        const double eps = 0.4;
        std::vector<int> brute = bruteOptimumEnds (ug, eps);
        std::vector<int> greedy = greedyEnds (ug, eps);
        std::cout << "  count-fail chain brute=" << endsToString (brute)
                  << " greedy=" << endsToString (greedy) << "\n";
        CHECK (vecEq (brute, {0, 4}));
        CHECK (vecEq (greedy, {1, 3, 4}));

        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, ug);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (eps);
        std::vector<int> lib = libEndsOrdered (rep, 0, 0, 0, 0);
        std::cout << "  count-fail chain library=" << endsToString (lib)
                  << "\n";
        CHECK (vecEq (lib, {0, 4}));
        CHECK (rep.outputSampleCount == 2);
    }

    // --- C6: gap and surface barriers on a dedicated pixel with a global
    // re-comparison that includes a surface step and one-sided limits. ---
    {
        const std::vector<V> bar = {
            mkVol (0.0, 1.0, 0.9),
            mkVol (1.0, 2.0, 0.1),
            mkSurf (2.0, 1.0, 1.0, 0.0, 0.0),
            mkVol (4.0, 5.0, 0.4, 0.1, 0.2, 0.3)
        };
        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, bar);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (0.30);
        // Run [0,1] merges; surface [2] preserved; gap splits run [3].
        CHECK (vecEq (libEndsOrdered (rep, 0, 0, 0, 0), {1, 2, 3}));
        std::vector<V> got = c.getPixel (0, 0);
        CHECK (got.size () == 3);
        CHECK (got[1].z == F (2.0f) && got[1].zb == F (2.0f) &&
               got[1].a == 1.0f && got[1].r == 1.0f);  // surface intact
        CHECK (got[2].z == F (4.0f) && got[2].zb == F (5.0f));

        // Whole-pixel oracle vs published output, including the surface
        // left/right limits; the report global point must agree.
        std::vector<RV> orig;
        for (const V &v : bar) orig.push_back (toRV (v));
        std::vector<RV> pub;
        for (const V &v : got) pub.push_back (toRV (v));
        RefHit gref = refMaxBetween (orig, pub, orig.front ().z,
                                    orig.back ().zb);
        CHECK_NEAR (rep.globalMaxError.error, gref.best, 1e-9);
        CHECK (rep.globalMaxError.channel ==
               std::string (RGBA_NAME (gref.channel)));
        CHECK_NEAR (rep.globalMaxError.depth, gref.depth, 1e-7);
        CHECK (rep.globalMaxError.side == gref.side);
        std::cout << "  barrier global max=" << gref.best
                  << " d=" << gref.depth << " ch=" << RGBA_NAME (gref.channel)
                  << " side=" << gref.side << "\n";
    }

    std::cout << "CONTINUOUS_BOUND_OK\n"
              << "  (section cumulative checks=" << g_checks << ")\n";
}

// ---------------------------------------------------------------------------
// Section 3: exhaustive partition verification over a generated small
// string corpus, plus greedy divergence accounting.
// ---------------------------------------------------------------------------

static std::vector<V>
makeCorpusChain (int n, uint64_t seed, int pattern, int colorMode)
{
    std::mt19937_64 rng (seed);
    std::uniform_real_distribution<double> u01 (0.0, 1.0);
    std::vector<double> marks;
    if (pattern == 0)
    {
        for (int i = 0; i <= n; ++i) marks.push_back (static_cast<double> (i));
    }
    else if (pattern == 1)
    {
        double m = 0.0;
        marks.push_back (m);
        const double widths[4] = {0.5, 1.0, 1.5, 2.0};
        for (int i = 0; i < n; ++i)
        {
            m += widths[static_cast<int> (rng () % 4)];
            marks.push_back (m);
        }
    }
    else
    {
        const double base[6] = {0.0, 0.5, 1.0, 2.0, 3.0, 5.0};
        for (int i = 0; i <= n; ++i)
            marks.push_back (base[i % 6] + (i >= 6 ? 6.0 * (i / 6) : 0.0));
    }

    const double alphaGrid[5] = {0.1, 0.25, 0.5, 0.75, 0.9};
    std::vector<V> chain;
    for (int i = 0; i < n; ++i)
    {
        double a;
        if (colorMode == 4)
            a = alphaGrid[static_cast<int> (rng () % 5)];
        else
            a = alphaGrid[(i * 2 + static_cast<int> (seed & 7)) % 5];

        double r = 0.0, g = 0.0, b = 0.0;
        if (colorMode == 1)
        {
            r = g = b = a;
        }
        else if (colorMode == 2)
        {
            const double cs[4] = {0.25, 0.5, 0.75, 1.0};
            r = a * cs[static_cast<int> (rng () % 4)];
            g = a * cs[static_cast<int> (rng () % 4)];
            b = a * cs[static_cast<int> (rng () % 4)];
        }
        else if (colorMode == 3)
        {
            r = std::min (a, u01 (rng) * a);
            g = std::min (a, u01 (rng) * a);
            b = std::min (a, u01 (rng) * a);
        }
        chain.push_back (mkVol (marks[i], marks[i+1], a, r, g, b));
    }
    return chain;
}

static void
testGlobalMinimum ()
{
    std::cout << "[global-min] exhaustive partition cross check\n";

    int cases = 0;
    int greedyDivergences = 0;
    int libraryMatches = 0;

    auto runCase = [&](const std::vector<V> &chain, double eps) {
        ++cases;
        std::vector<int> brute = bruteOptimumEnds (chain, eps);
        CHECK (!brute.empty ());  // singletons always form a legal partition
        std::vector<int> greedy = greedyEnds (chain, eps);
        if (greedy != brute) ++greedyDivergences;

        Canvas c (Box2i (V2i (0, 0), V2i (0, 0)));
        c.setPixel (0, 0, chain);
        DeepVolumeCompactionReport rep = c.img.compactVolumes (eps);
        std::vector<int> lib = libEndsOrdered (rep, 0, 0, 0, 0);

        if (lib != brute)
        {
            std::ostringstream os;
            os << "partition mismatch n=" << chain.size ()
               << " eps=" << eps << "\n  chain:";
            for (const V &v : chain)
                os << " [" << v.z << "," << v.zb << " A=" << v.a
                   << " RGB=" << v.r << "," << v.g << "," << v.b << "]";
            os << "\n  brute=" << endsToString (brute)
               << " greedy=" << endsToString (greedy)
               << " library=" << endsToString (lib) << "\n";
            throw std::runtime_error (os.str ());
        }
        ++libraryMatches;

        // Every chosen merged segment's reported error must agree with the
        // independent oracle for its exact original range.
        for (const DeepVolumeSegmentRecord &s : rep.segments)
        {
            if (!s.merged) continue;
            RefHit h;
            CHECK (refGroupLegal (chain,
                                  static_cast<int> (s.originalBegin),
                                  static_cast<int> (s.originalEnd),
                                  eps + 1.0, &h)); // legality already implied
            CHECK_NEAR (s.localMaxError, h.best, 1e-9);
            CHECK (s.localMaxError <= eps + 1e-12);
        }
    };

    // Structured small-string grid: n=1..4, several depth/color patterns
    // and epsilon values with margins above roundoff.  Every partition of
    // every string is enumerated inside bruteOptimumEnds (2^(n-1) masks).
    // A dedicated eps=0 cross-check lives in testContinuous.
    const double epsSet[] = {1e-9, 1e-6, 0.02, 0.08, 0.2};
    uint64_t seed = 1000;
    for (int n = 1; n <= 4; ++n)
    {
        for (int pattern = 0; pattern < 3; ++pattern)
        {
            for (int colorMode = 0; colorMode < 4; ++colorMode)
            {
                // Deterministic but varied alpha sequences per cell.
                for (int variant = 0; variant < 6; ++variant)
                {
                    std::vector<V> chain =
                        makeCorpusChain (n, seed + variant * 7919ULL,
                                         pattern, colorMode);
                    for (double eps : epsSet)
                        runCase (chain, eps);
                }
            }
            seed += 1000003ULL;
        }
    }

    // Larger randomized strings (n=5..7) at coarser tolerances.
    for (int t = 0; t < 120; ++t)
    {
        const int n = 5 + (t % 3);
        std::vector<V> chain =
            makeCorpusChain (n, 5000ULL + t * 104729ULL, t % 3, 4);
        const double eps = (t % 2 == 0) ? 0.05 : 0.2;
        runCase (chain, eps);
    }

    std::cout << "  exhaustive corpus cases=" << cases
              << " library==brute=" << libraryMatches
              << " greedy-divergent=" << greedyDivergences << "\n";
    CHECK (cases >= 1500);
    CHECK (libraryMatches == cases);
    CHECK (greedyDivergences > 0);  // hardcoded tie/count cases included too

    std::cout << "GLOBAL_MINIMUM_OK\n"
              << "  (section cumulative checks=" << g_checks << ")\n";
}

// ---------------------------------------------------------------------------
// Section 4: real scanline + tiled EXR round trips, report cross-check and
// CompositeDeepScanLine terminal over.
// ---------------------------------------------------------------------------

static const int COMP_CW = 8;   // slice row stride in floats
static const int COMP_CH = 8;   // buffer rows (absolute y up to 7)

static void
compositeFile (const std::string &path, const Box2i &dw,
               std::vector<float> &a, std::vector<float> &r,
               std::vector<float> &g, std::vector<float> &b)
{
    DeepScanLineInputFile in (path.c_str ());
    CompositeDeepScanLine comp;
    comp.addSource (&in);

    a.assign (COMP_CW * COMP_CH, -1.0f);
    r.assign (COMP_CW * COMP_CH, -1.0f);
    g.assign (COMP_CW * COMP_CH, -1.0f);
    b.assign (COMP_CW * COMP_CH, -1.0f);

    FrameBuffer fb;
    fb.insert ("A", Slice (FLOAT, reinterpret_cast<char *> (a.data ()),
                            sizeof (float), COMP_CW * sizeof (float)));
    fb.insert ("R", Slice (FLOAT, reinterpret_cast<char *> (r.data ()),
                            sizeof (float), COMP_CW * sizeof (float)));
    fb.insert ("G", Slice (FLOAT, reinterpret_cast<char *> (g.data ()),
                            sizeof (float), COMP_CW * sizeof (float)));
    fb.insert ("B", Slice (FLOAT, reinterpret_cast<char *> (b.data ()),
                            sizeof (float), COMP_CW * sizeof (float)));
    comp.setFrameBuffer (fb);
    comp.readPixels (dw.min.y, dw.max.y);
}

static void
fillStorageLayout (Canvas &c, std::map<std::pair<int,int>, std::vector<V>> &layout)
{
    const Box2i dw (V2i (2, 3), V2i (6, 7));

    layout[{2, 3}] = exactPair (0.0, 1.0, 0.5, 0.25, 0.25, 0.25);
    c.setPixel (2, 3, layout[{2, 3}]);

    // Color-kink pair: matching alpha rate but switching straight color.
    layout[{3, 3}] = {
        mkVol (0.0, 1.0, 0.5, 0.5, 0.1, 0.0),
        mkVol (1.0, 2.0, 0.5, 0.0, 0.5, 0.1)
    };
    c.setPixel (3, 3, layout[{3, 3}]);

    // Barrier pixel: volume + surface + gap volume.
    layout[{4, 3}] = {
        mkVol (0.0, 1.0, 0.5, 0.25, 0.0, 0.0),
        mkSurf (1.0, 1.0, 1.0, 0.0, 0.0),
        mkVol (3.0, 4.0, 0.5, 0.0, 0.25, 0.0)
    };
    c.setPixel (4, 3, layout[{4, 3}]);

    // Dense/sparse pair (merges at the generous storage epsilon).
    layout[{2, 4}] = {
        mkVol (0.0, 1.0, 0.9),
        mkVol (1.0, 2.0, 0.1)
    };
    c.setPixel (2, 4, layout[{2, 4}]);

    // Zero-alpha triple.
    layout[{3, 4}] = {
        mkVol (0.0, 1.0, 0.0),
        mkVol (1.0, 2.0, 0.0),
        mkVol (2.0, 3.0, 0.0)
    };
    c.setPixel (3, 4, layout[{3, 4}]);

    // Colored surface.
    layout[{5, 5}] = {mkSurf (5.0, 1.0, 0.8, 0.2, 0.1)};
    c.setPixel (5, 5, layout[{5, 5}]);

    // Offset corner pair.
    layout[{6, 7}] = exactPair (0.0, 0.5, 0.75, 0.3, 0.2, 0.1);
    c.setPixel (6, 7, layout[{6, 7}]);

    // Every other pixel in the window stays empty.
    (void) dw;
}

static void
testStorage (const std::string &dir)
{
    std::cout << "[storage] scanline + tiled EXR round trips and composite\n";

    const Box2i dw (V2i (2, 3), V2i (6, 7));
    const double EPS = 0.5;

    // Original image saved before compaction (both file flavors).
    Canvas orig (dw);
    std::map<std::pair<int,int>, std::vector<V>> layout;
    fillStorageLayout (orig, layout);

    const std::string origScan = dir + "/dr_orig_scan.exr";
    const std::string origTile = dir + "/dr_orig_tile.exr";
    saveDeepImage (origScan, orig.img);
    {
        Header hdr;
        hdr.displayWindow () = orig.img.dataWindow ();
        hdr.setTileDescription (TileDescription (4, 4));
        saveDeepImage (origTile, hdr, orig.img);
    }

    // Compacted image.
    Canvas comp (dw);
    std::map<std::pair<int,int>, std::vector<V>> layout2;
    fillStorageLayout (comp, layout2);
    DeepVolumeCompactionReport rep = comp.img.compactVolumes (EPS);
    CHECK (rep.originalSampleCount == 15);
    CHECK (rep.outputSampleCount == 9);
    CHECK (rep.segments.size () == 9);

    const std::string compScan = dir + "/dr_compact_scan.exr";
    const std::string compTile = dir + "/dr_compact_tile.exr";
    saveDeepImage (compScan, comp.img);
    {
        Header hdr;
        hdr.displayWindow () = comp.img.dataWindow ();
        hdr.setTileDescription (TileDescription (4, 4));
        saveDeepImage (compTile, hdr, comp.img);
    }

    // Reload through the real deep scanline and tiled readers.
    DeepImage rs;
    DeepImage rt;
    loadDeepImage (compScan, rs);
    loadDeepImage (compTile, rt);
    CHECK (rs.dataWindow () == dw);
    CHECK (rt.dataWindow () == dw);
    CHECK (rs.levelMode () == ONE_LEVEL);
    CHECK (rt.levelMode () == ONE_LEVEL);

    // Sample tables and all channel values match the live compacted image
    // and the report, for every pixel of the offset window.
    for (int y = dw.min.y; y <= dw.max.y; ++y)
    {
        for (int x = dw.min.x; x <= dw.max.x; ++x)
        {
            std::vector<V> live = comp.getPixel (x, y);
            DeepImageLevel &rsL = rs.level ();
            DeepImageLevel &rtL = rt.level ();
            const unsigned int nRs = rsL.sampleCounts () (x, y);
            const unsigned int nRt = rtL.sampleCounts () (x, y);
            CHECK (nRs == live.size ());
            CHECK (nRt == live.size ());

            const float *rsZ  = rsL.typedChannel<float> ("Z") (x, y);
            const float *rsZB = rsL.typedChannel<float> ("ZBack") (x, y);
            const float *rsA  = rsL.typedChannel<float> ("A") (x, y);
            const float *rsR  = rsL.typedChannel<float> ("R") (x, y);
            const float *rsG  = rsL.typedChannel<float> ("G") (x, y);
            const float *rsB  = rsL.typedChannel<float> ("B") (x, y);
            const float *rtZ  = rtL.typedChannel<float> ("Z") (x, y);
            const float *rtZB = rtL.typedChannel<float> ("ZBack") (x, y);
            const float *rtA  = rtL.typedChannel<float> ("A") (x, y);
            const float *rtR  = rtL.typedChannel<float> ("R") (x, y);
            const float *rtG  = rtL.typedChannel<float> ("G") (x, y);
            const float *rtB  = rtL.typedChannel<float> ("B") (x, y);

            for (unsigned int i = 0; i < nRs; ++i)
            {
                CHECK (rsZ[i] == live[i].z && rsZB[i] == live[i].zb &&
                       rsA[i] == live[i].a && rsR[i] == live[i].r &&
                       rsG[i] == live[i].g && rsB[i] == live[i].b);
                CHECK (rtZ[i] == live[i].z && rtZB[i] == live[i].zb &&
                       rtA[i] == live[i].a && rtR[i] == live[i].r &&
                       rtG[i] == live[i].g && rtB[i] == live[i].b);
            }

            // Report records for this pixel agree with reloaded storage.
            unsigned int recCount = 0;
            for (const DeepVolumeSegmentRecord &s : rep.segments)
            {
                if (s.x == x && s.y == y && s.levelX == 0 && s.levelY == 0)
                {
                    ++recCount;
                    CHECK (s.outputIndex == recCount - 1);
                    CHECK (rsZ[s.outputIndex] == s.z);
                    CHECK (rsZB[s.outputIndex] == s.zBack);
                    CHECK (rsA[s.outputIndex] == s.alpha);
                    CHECK (rsR[s.outputIndex] == s.r);
                    CHECK (rsG[s.outputIndex] == s.g);
                    CHECK (rsB[s.outputIndex] == s.b);
                }
            }
            CHECK (recCount == nRs);
        }
    }

    // Re-compression of both reloaded images must work and not grow.
    {
        DeepVolumeCompactionReport r2 = rs.compactVolumes (EPS);
        CHECK (r2.outputSampleCount <= rep.outputSampleCount);
        DeepVolumeCompactionReport r3 = rt.compactVolumes (EPS);
        CHECK (r3.outputSampleCount <= rep.outputSampleCount);

        const std::string recomp = dir + "/dr_recompact.exr";
        saveDeepImage (recomp, rs);
        DeepImage rl;
        loadDeepImage (recomp, rl);
        CHECK (rl.dataWindow () == dw);
        CHECK (rl.level ().sampleCounts () (2, 3) >= 1);
    }

    // Post-compaction mutation paths on the live image: change sample
    // count (append zero samples, then restore), shift pixels, save and
    // reload, and compact again.
    {
        DeepImageLevel &l = comp.level ();
        const unsigned int c55 = l.sampleCounts () (5, 5);
        CHECK (c55 == 1);  // colored surface
        l.sampleCounts ().set (5, 5, c55 + 2);
        CHECK (l.sampleCounts () (5, 5) == 3);
        CHECK (l.typedChannel<float> ("A") (5, 5)[0] == 1.0f);
        CHECK (l.typedChannel<float> ("A") (5, 5)[1] == 0.0f);
        CHECK (l.typedChannel<float> ("A") (5, 5)[2] == 0.0f);
        CHECK (l.typedChannel<float> ("R") (5, 5)[1] == 0.0f);
        l.sampleCounts ().set (5, 5, c55);
        CHECK (l.sampleCounts () (5, 5) == 1);
        CHECK (l.typedChannel<float> ("R") (5, 5)[0] == F (0.8));

        comp.img.shiftPixels (1, 1);
        CHECK (comp.img.dataWindow () == Box2i (V2i (3, 4), V2i (7, 8)));
        // Pixel (2,3) moved to (3,4); its compacted single sample is there.
        std::vector<V> moved = comp.getPixel (3, 4);
        CHECK (moved.size () == 1);
        CHECK (moved[0].z == F (0.0f) && moved[0].zb == F (2.0f));
        CHECK (comp.level ().sampleCounts () (2, 3) == 0);  // old spot empty

        const std::string shifted = dir + "/dr_shifted.exr";
        saveDeepImage (shifted, comp.img);
        DeepImage rsh;
        loadDeepImage (shifted, rsh);
        CHECK (rsh.dataWindow () == Box2i (V2i (3, 4), V2i (7, 8)));
        CHECK (rsh.level ().sampleCounts () (3, 4) == 1);
        DeepVolumeCompactionReport sr = rsh.compactVolumes (0.1);
        CHECK (sr.originalSampleCount >= 1);
    }

    // Composite the ORIGINAL and COMPACTED real scanline files with the
    // existing CompositeDeepScanLine and check terminal over against the
    // independent double reference and each other.
    std::vector<float> oa, or_, og, ob, ca, cr, cg, cb;
    compositeFile (origScan, dw, oa, or_, og, ob);
    compositeFile (compScan, dw, ca, cr, cg, cb);

    for (auto &kv : layout)
    {
        const int x = kv.first.first, y = kv.first.second;
        const size_t idx = static_cast<size_t> (y) * COMP_CW + x;

        double term[4] = {0.0, 0.0, 0.0, 0.0};
        for (const V &v : kv.second)
            refOver (term, toRV (v));

        // Reference terminal over matches the real compositor on the
        // original (unoverlapping, ordered) samples.
        CHECK_NEAR (oa[idx], term[0], 1e-5);
        CHECK_NEAR (or_[idx], term[1], 1e-5);
        CHECK_NEAR (og[idx], term[2], 1e-5);
        CHECK_NEAR (ob[idx], term[3], 1e-5);

        // Compacted file terminal over matches the same terminal value
        // (each merged group stores exactly that over result as FLOAT).
        CHECK_NEAR (ca[idx], term[0], 1e-5);
        CHECK_NEAR (cr[idx], term[1], 1e-5);
        CHECK_NEAR (cg[idx], term[2], 1e-5);
        CHECK_NEAR (cb[idx], term[3], 1e-5);

        // Original vs compacted compositing agree.
        CHECK_NEAR (oa[idx], ca[idx], 1e-5);
        CHECK_NEAR (or_[idx], cr[idx], 1e-5);
        CHECK_NEAR (og[idx], cg[idx], 1e-5);
        CHECK_NEAR (ob[idx], cb[idx], 1e-5);
    }

    // Empty pixels composite to transparent black.
    for (int y = dw.min.y; y <= dw.max.y; ++y)
    {
        for (int x = dw.min.x; x <= dw.max.x; ++x)
        {
            if (layout.find ({x, y}) == layout.end ())
            {
                const size_t idx = static_cast<size_t> (y) * COMP_CW + x;
                CHECK (oa[idx] == 0.0f && or_[idx] == 0.0f &&
                       og[idx] == 0.0f && ob[idx] == 0.0f);
                CHECK (ca[idx] == 0.0f && cr[idx] == 0.0f &&
                       cg[idx] == 0.0f && cb[idx] == 0.0f);
            }
        }
    }

    // A couple of exact terminal values from the layout.
    {
        const size_t i23 = static_cast<size_t> (3) * COMP_CW + 2;
        CHECK_NEAR (ca[i23], 0.75f, 1e-7);
        CHECK_NEAR (cr[i23], 0.375f, 1e-7);
        CHECK_NEAR (cg[i23], 0.375f, 1e-7);
        CHECK_NEAR (cb[i23], 0.375f, 1e-7);

        const size_t i55 = static_cast<size_t> (5) * COMP_CW + 5;
        CHECK_NEAR (ca[i55], 1.0f, 1e-7);
        CHECK_NEAR (cr[i55], 0.8f, 1e-7);
        CHECK_NEAR (cg[i55], 0.2f, 1e-7);
        CHECK_NEAR (cb[i55], 0.1f, 1e-7);
    }

    std::cout << "  composite terminal-over cross check passed for "
              << layout.size () << " populated pixels\n";
    std::cout << "DEEP_STORAGE_OK\n"
              << "  (section cumulative checks=" << g_checks << ")\n";
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int
main (int argc, char **argv)
{
    try
    {
        setGlobalThreadCount (0);

        std::string dir = (argc > 1) ? std::string (argv[1]) : std::string (".");
        std::cout << "deep_reduce: scratch directory " << dir << "\n";

        testNormal ();
        testContinuous ();
        testGlobalMinimum ();
        testStorage (dir);

        std::cout << "DEEP_REDUCE_ALL_PASS total_checks=" << g_checks << "\n";
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << "DEEP_REDUCE_FAIL: " << e.what () << "\n";
        return 1;
    }
    catch (...)
    {
        std::cerr << "DEEP_REDUCE_FAIL: unknown exception\n";
        return 1;
    }
}
