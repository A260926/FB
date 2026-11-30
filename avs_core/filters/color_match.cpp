// AviSynth+ ColorMatch filter
//
// Color transfer between two clips by matching the joint first- and
// second-order statistics (mean and full 3x3 covariance) in normalized
// BT.709 Y/Cb/Cr space. The transport is the symmetric positive definite
// linear map (a.k.a. optimal transport / linear color transfer):
//
//   A = Cs^(-1/2) (Cs^(1/2) Cr Cs^(1/2))^(1/2) Cs^(-1/2)
//
// with the symmetric positive (principal) matrix square root. It is NOT a
// per-channel standard-deviation match and NOT a Cholesky factor.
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

#include "color_match.h"

#include <cmath>
#include <math.h>
#include <float.h>
#include <stdint.h>
#include <string.h>

#include <vector>

#ifdef AVS_WINDOWS
    #include <avs/win.h>
#else
    #include <avs/posix.h>
#endif

#include <avs/minmax.h>
#include "../core/internal.h"
#include "../convert/frame_prop_enums.h"

namespace {

// ---------------------------------------------------------------------------
// Small fixed-size dense matrix helpers (row major, doubles).
// ---------------------------------------------------------------------------

struct Mat3
{
    double m[9];
    Mat3() { memset(m, 0, sizeof(m)); }
};

static inline double& at(Mat3& a, int r, int c) { return a.m[r * 3 + c]; }
static inline double atc(const Mat3& a, int r, int c) { return a.m[r * 3 + c]; }

static Mat3 mul(const Mat3& a, const Mat3& b)
{
    Mat3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            double s = 0.0;
            for (int k = 0; k < 3; ++k)
                s += atc(a, i, k) * atc(b, k, j);
            r.m[i * 3 + j] = s;
        }
    return r;
}

// Jacobi eigenvalue decomposition of a real symmetric 3x3 matrix.
// d receives the eigenvalues, v the orthonormal eigenvectors column-wise.
static void jacobi_eigen3(Mat3 a, double d[3], Mat3& v)
{
    v = Mat3();
    at(v, 0, 0) = at(v, 1, 1) = at(v, 2, 2) = 1.0;

    for (int sweep = 0; sweep < 64; ++sweep)
    {
        double off = fabs(atc(a, 0, 1)) + fabs(atc(a, 0, 2)) + fabs(atc(a, 1, 2));
        if (off < 1e-300)
            break;

        for (int p = 0; p < 3; ++p)
        {
            for (int q = p + 1; q < 3; ++q)
            {
                double apq = atc(a, p, q);
                if (fabs(apq) < 1e-300)
                    continue;
                double app = atc(a, p, p);
                double aqq = atc(a, q, q);
                double phi = 0.5 * atan2(2.0 * apq, aqq - app);
                double c = cos(phi);
                double s = sin(phi);

                // rotate rows/columns p and q
                for (int k = 0; k < 3; ++k)
                {
                    double akp = atc(a, k, p);
                    double akq = atc(a, k, q);
                    at(a, k, p) = c * akp - s * akq;
                    at(a, k, q) = s * akp + c * akq;
                }
                for (int k = 0; k < 3; ++k)
                {
                    double apk = atc(a, p, k);
                    double aqk = atc(a, q, k);
                    at(a, p, k) = c * apk - s * aqk;
                    at(a, q, k) = s * apk + c * aqk;
                }
                for (int k = 0; k < 3; ++k)
                {
                    double vkp = atc(v, k, p);
                    double vkq = atc(v, k, q);
                    at(v, k, p) = c * vkp - s * vkq;
                    at(v, k, q) = s * vkp + c * vkq;
                }
            }
        }
    }

    d[0] = atc(a, 0, 0);
    d[1] = atc(a, 1, 1);
    d[2] = atc(a, 2, 2);

    // Guard against tiny negative values from round-off; the regularized
    // input covariance is strictly positive, so these stay well behaved.
    for (int i = 0; i < 3; ++i)
        if (!(d[i] > 0.0))
            d[i] = DBL_MIN;
}

// Reassemble f(A) from an eigendecomposition: V diag(f(d)) V^T.
template <typename F>
static Mat3 eigen_rebuild(const Mat3& v, const double d[3], F fn)
{
    Mat3 r;
    for (int i = 0; i < 3; ++i)
    {
        double fi = fn(d[i]);
        for (int rr = 0; rr < 3; ++rr)
            for (int cc = 0; cc < 3; ++cc)
                r.m[rr * 3 + cc] += atc(v, rr, i) * fi * atc(v, cc, i);
    }
    return r;
}

static Mat3 sym_sqrt(const Mat3& a)
{
    double d[3];
    Mat3 v;
    jacobi_eigen3(a, d, v);
    return eigen_rebuild(v, d, [](double x) { return sqrt(x); });
}

static Mat3 sym_invsqrt(const Mat3& a)
{
    double d[3];
    Mat3 v;
    jacobi_eigen3(a, d, v);
    return eigen_rebuild(v, d, [](double x) { return 1.0 / sqrt(x); });
}

// ---------------------------------------------------------------------------
// Frame description and normalization constants.
// ---------------------------------------------------------------------------

struct ClipGeom
{
    int width;
    int height;
    int cwidth;
    int cheight;
    int bits;
    int maxcode;
    bool is420;
    bool has_alpha;
    bool full_range;
};

// Read and validate the frame properties that ColorMatch cares about.
// _ColorRange uses the task convention (0 = full, 1 = limited); absent means
// limited. An explicit _Matrix other than BT.709 is rejected, with the legacy
// ST170 (6) and "unspecified" (2) defaults tolerated because stock clips such
// as BlankClip emit them. For 4:2:0 only center chroma location (1) is valid.
static void validate_props(const AVSMap* props, bool is420, IScriptEnvironment* env)
{
    if (env->propGetType(props, "_ColorRange") == PROPTYPE_INT)
    {
        int err = 0;
        int64_t range = env->propGetInt(props, "_ColorRange", 0, &err);
        if (err == 0 && range != 0 && range != 1)
            env->ThrowError("ColorMatch: invalid _ColorRange, only 0 (full) or 1 (limited) are supported");
    }

    if (env->propGetType(props, "_Matrix") == PROPTYPE_INT)
    {
        int err = 0;
        int64_t matrix = env->propGetInt(props, "_Matrix", 0, &err);
        if (err == 0 && matrix != AVS_MATRIX_BT709
            && matrix != AVS_MATRIX_ST170_M
            && matrix != AVS_MATRIX_UNSPECIFIED)
            env->ThrowError("ColorMatch: only BT.709 (_Matrix=1) content is supported");
    }

    if (is420 && env->propGetType(props, "_ChromaLocation") == PROPTYPE_INT)
    {
        int err = 0;
        int64_t loc = env->propGetInt(props, "_ChromaLocation", 0, &err);
        if (err == 0 && loc != AVS_CHROMA_CENTER)
            env->ThrowError("ColorMatch: 4:2:0 content must use center chroma location (_ChromaLocation=1)");
    }
}

static bool range_is_full(const AVSMap* props, IScriptEnvironment* env)
{
    if (env->propGetType(props, "_ColorRange") == PROPTYPE_INT)
    {
        int err = 0;
        int64_t range = env->propGetInt(props, "_ColorRange", 0, &err);
        if (err == 0 && range == 0)
            return true; // full
    }
    return false; // default limited
}

// Normalize a raw code value into the shared working space.
static inline double norm_y(int code, const ClipGeom& g)
{
    if (g.full_range)
        return (double)code / (double)g.maxcode;
    const double scale = (double)(1 << (g.bits - 8));
    return ((double)code - 16.0 * scale) / (219.0 * scale);
}

static inline double norm_c(int code, const ClipGeom& g)
{
    if (g.full_range)
        return ((double)code - (double)(1 << (g.bits - 1))) / (double)g.maxcode;
    const double scale = (double)(1 << (g.bits - 8));
    return ((double)code - 128.0 * scale) / (224.0 * scale);
}

// Inverse normalization back to the source code domain (unrounded, unclamped).
static inline double denorm_y(double v, const ClipGeom& g)
{
    if (g.full_range)
        return v * (double)g.maxcode;
    const double scale = (double)(1 << (g.bits - 8));
    return v * (219.0 * scale) + 16.0 * scale;
}

static inline double denorm_c(double v, const ClipGeom& g)
{
    if (g.full_range)
        return v * (double)g.maxcode + (double)(1 << (g.bits - 1));
    const double scale = (double)(1 << (g.bits - 8));
    return v * (224.0 * scale) + 128.0 * scale;
}

static inline int quantize(double v, int maxcode)
{
    long q = (long)floor(v + 0.5); // round to nearest, halves away from zero/up
    if (q < 0) q = 0;
    if (q > maxcode) q = maxcode;
    return (int)q;
}

static inline int read_sample(const BYTE* p, int pixelsize)
{
    return pixelsize == 1 ? (int)(*p) : (int)(*reinterpret_cast<const uint16_t*>(p));
}

static inline void write_sample(BYTE* p, int pixelsize, int value)
{
    if (pixelsize == 1)
        *p = (BYTE)value;
    else
        *reinterpret_cast<uint16_t*>(p) = (uint16_t)value;
}

// Bilinear reconstruction of a subsampled chroma plane onto every luma pixel
// center. Center siting: chroma sample (cx, cy) is at luma (2cx+0.5, 2cy+0.5).
// Coordinates outside the plane are extended to the nearest valid sample.
static double reconstruct_chroma(const BYTE* plane, int pitch_bytes, int pixelsize,
                                 int cwidth, int cheight, int x, int y,
                                 const ClipGeom& g)
{
    const double gx = ((double)x - 0.5) * 0.5;
    const double gy = ((double)y - 0.5) * 0.5;
    int x0 = (int)floor(gx);
    int y0 = (int)floor(gy);
    double fx = gx - x0;
    double fy = gy - y0;

    int x1 = x0 + 1;
    int y1 = y0 + 1;
    if (x0 < 0) { x0 = 0; if (x1 < 0) x1 = 0; }
    if (y0 < 0) { y0 = 0; if (y1 < 0) y1 = 0; }
    if (x0 >= cwidth) x0 = cwidth - 1;
    if (x1 >= cwidth) x1 = cwidth - 1;
    if (y0 >= cheight) y0 = cheight - 1;
    if (y1 >= cheight) y1 = cheight - 1;

    const int pitch = pitch_bytes / pixelsize;
    auto samp = [&](int xx, int yy) -> double {
        return norm_c(read_sample(plane + (yy * pitch + xx) * pixelsize, pixelsize), g);
    };

    double top = samp(x0, y0) * (1.0 - fx) + samp(x1, y0) * fx;
    double bot = samp(x0, y1) * (1.0 - fx) + samp(x1, y1) * fx;
    return top * (1.0 - fy) + bot * fy;
}

struct Stats
{
    double mu[3];
    Mat3 cov;
    double weight_sum;
};

// Gather the per-luma-grid normalized colors and alpha weights for one frame.
struct Grid
{
    std::vector<double> y, cb, cr, w; // each width*height
    double weight_sum;
};

static Grid build_grid(PVideoFrame frame, const ClipGeom& g, int pixelsize)
{
    const int n = g.width * g.height;
    Grid grid;
    grid.y.resize(n);
    grid.cb.resize(n);
    grid.cr.resize(n);
    grid.w.resize(n);

    const BYTE* pY = frame->GetReadPtr(PLANAR_Y);
    const int pitchY = frame->GetPitch(PLANAR_Y);
    const BYTE* pA = g.has_alpha ? frame->GetReadPtr(PLANAR_A) : nullptr;
    const int pitchA = g.has_alpha ? frame->GetPitch(PLANAR_A) : 0;

    const BYTE* pU = frame->GetReadPtr(PLANAR_U);
    const BYTE* pV = frame->GetReadPtr(PLANAR_V);
    const int pitchU = frame->GetPitch(PLANAR_U);
    const int pitchV = frame->GetPitch(PLANAR_V);

    const double inv_max = 1.0 / (double)g.maxcode;
    double weight_sum = 0.0;

    for (int yy = 0; yy < g.height; ++yy)
    {
        const BYTE* rowY = pY + yy * pitchY;
        const BYTE* rowA = pA ? pA + yy * pitchA : nullptr;
        for (int xx = 0; xx < g.width; ++xx)
        {
            const int idx = yy * g.width + xx;
            double weight;
            if (pA)
                weight = (double)read_sample(rowA + xx * pixelsize, pixelsize) * inv_max;
            else
                weight = 1.0;
            grid.w[idx] = weight;
            weight_sum += weight;

            grid.y[idx] = norm_y(read_sample(rowY + xx * pixelsize, pixelsize), g);

            if (!g.is420)
            {
                grid.cb[idx] = norm_c(read_sample(pU + yy * pitchU + xx * pixelsize, pixelsize), g);
                grid.cr[idx] = norm_c(read_sample(pV + yy * pitchV + xx * pixelsize, pixelsize), g);
            }
            else
            {
                grid.cb[idx] = reconstruct_chroma(pU, pitchU, pixelsize, g.cwidth, g.cheight, xx, yy, g);
                grid.cr[idx] = reconstruct_chroma(pV, pitchV, pixelsize, g.cwidth, g.cheight, xx, yy, g);
            }
        }
    }

    grid.weight_sum = weight_sum;
    return grid;
}

static Stats compute_stats(const Grid& grid)
{
    Stats s;
    s.weight_sum = grid.weight_sum;
    const int n = (int)grid.y.size();
    double sum[3] = {0.0, 0.0, 0.0};
    for (int i = 0; i < n; ++i)
    {
        const double w = grid.w[i];
        sum[0] += w * grid.y[i];
        sum[1] += w * grid.cb[i];
        sum[2] += w * grid.cr[i];
    }
    const double inv = 1.0 / s.weight_sum;
    s.mu[0] = sum[0] * inv;
    s.mu[1] = sum[1] * inv;
    s.mu[2] = sum[2] * inv;

    double c00 = 0, c01 = 0, c02 = 0, c11 = 0, c12 = 0, c22 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = grid.w[i];
        const double d0 = grid.y[i] - s.mu[0];
        const double d1 = grid.cb[i] - s.mu[1];
        const double d2 = grid.cr[i] - s.mu[2];
        c00 += w * d0 * d0;
        c01 += w * d0 * d1;
        c02 += w * d0 * d2;
        c11 += w * d1 * d1;
        c12 += w * d1 * d2;
        c22 += w * d2 * d2;
    }
    at(s.cov, 0, 0) = c00 * inv;
    at(s.cov, 0, 1) = at(s.cov, 1, 0) = c01 * inv;
    at(s.cov, 0, 2) = at(s.cov, 2, 0) = c02 * inv;
    at(s.cov, 1, 1) = c11 * inv;
    at(s.cov, 1, 2) = at(s.cov, 2, 1) = c12 * inv;
    at(s.cov, 2, 2) = c22 * inv;
    return s;
}

// SPD optimal transport map with covariance regularization 1e-6 * I.
static Mat3 transport_map(const Mat3& cs_in, const Mat3& cr_in)
{
    Mat3 cs = cs_in;
    Mat3 cr = cr_in;
    for (int i = 0; i < 3; ++i)
    {
        cs.m[i * 3 + i] += 1e-6;
        cr.m[i * 3 + i] += 1e-6;
    }

    Mat3 cs_sqrt = sym_sqrt(cs);
    Mat3 cs_invsqrt = sym_invsqrt(cs);
    Mat3 mid = mul(mul(cs_sqrt, cr), cs_sqrt);
    // Symmetrize to remove round-off before taking the principal root.
    for (int r = 0; r < 3; ++r)
        for (int c = r + 1; c < 3; ++c)
        {
            double v = 0.5 * (atc(mid, r, c) + atc(mid, c, r));
            at(mid, r, c) = at(mid, c, r) = v;
        }
    Mat3 mid_sqrt = sym_sqrt(mid);
    return mul(mul(cs_invsqrt, mid_sqrt), cs_invsqrt);
}

static ClipGeom geom_of(const VideoInfo& vi)
{
    ClipGeom g;
    g.width = vi.width;
    g.height = vi.height;
    g.bits = vi.BitsPerComponent();
    g.maxcode = (1 << g.bits) - 1;
    g.is420 = (vi.GetPlaneWidthSubsampling(PLANAR_U) == 1);
    g.has_alpha = vi.IsYUVA();
    g.cwidth = g.is420 ? (g.width + 1) / 2 : g.width;
    g.cheight = g.is420 ? (g.height + 1) / 2 : g.height;
    g.full_range = false;
    return g;
}

} // namespace

// ---------------------------------------------------------------------------
// Filter
// ---------------------------------------------------------------------------

ColorMatch::ColorMatch(PClip source, PClip reference, double strength_in, IScriptEnvironment* env)
    : GenericVideoFilter(source), ref(reference), strength(strength_in)
{
    if (!std::isfinite(strength) || strength < 0.0 || strength > 1.0)
        env->ThrowError("ColorMatch: strength must be a finite value in [0.0, 1.0]");

    const VideoInfo& vis = vi;
    const VideoInfo& vir = ref->GetVideoInfo();

    auto supported = [](const VideoInfo& v) {
        if (!v.IsPlanar() || (!v.IsYUV() && !v.IsYUVA()))
            return false;
        const int bits = v.BitsPerComponent();
        if (v.ComponentSize() != 1 && v.ComponentSize() != 2)
            return false;
        if (bits != 8 && bits != 10 && bits != 12 && bits != 14 && bits != 16)
            return false;
        const int ssx = v.GetPlaneWidthSubsampling(PLANAR_U);
        const int ssy = v.GetPlaneHeightSubsampling(PLANAR_U);
        const bool ok444 = (ssx == 0 && ssy == 0);
        const bool ok420 = (ssx == 1 && ssy == 1);
        return ok444 || ok420;
    };

    if (!supported(vis))
        env->ThrowError("ColorMatch: source must be 8/10/16-bit planar YUV/YUVA in 4:4:4 or 4:2:0");
    if (!supported(vir))
        env->ThrowError("ColorMatch: reference must be 8/10/16-bit planar YUV/YUVA in 4:4:4 or 4:2:0");

    if (vir.num_frames != 1 && vir.num_frames != vis.num_frames)
        env->ThrowError("ColorMatch: reference must be a single frame or have the same frame count as source");

    single_frame_ref = (vir.num_frames == 1);

    src_is420 = (vis.GetPlaneWidthSubsampling(PLANAR_U) == 1);
    src_has_alpha = vis.IsYUVA();

    // Validate properties of the first frames up front; per-frame validation
    // continues in GetFrame because properties may differ across frames.
    PVideoFrame fs = child->GetFrame(0, env);
    PVideoFrame fr = ref->GetFrame(0, env);
    validate_props(env->getFramePropsRO(fs), src_is420, env);
    validate_props(env->getFramePropsRO(fr),
                   vir.GetPlaneWidthSubsampling(PLANAR_U) == 1, env);
}

PVideoFrame __stdcall ColorMatch::GetFrame(int n, IScriptEnvironment* env)
{
    PVideoFrame src = child->GetFrame(n, env);

    // strength 0 must reproduce the source byte for byte.
    if (strength == 0.0)
        return src;

    const int ref_n = single_frame_ref ? 0 : n;
    PVideoFrame rframe = ref->GetFrame(ref_n, env);

    ClipGeom gs = geom_of(vi);
    ClipGeom gr = geom_of(ref->GetVideoInfo());
    gs.full_range = range_is_full(env->getFramePropsRO(src), env);
    gr.full_range = range_is_full(env->getFramePropsRO(rframe), env);

    validate_props(env->getFramePropsRO(src), gs.is420, env);
    validate_props(env->getFramePropsRO(rframe), gr.is420, env);

    const int pixelsize = vi.ComponentSize();

    Grid sgrid = build_grid(src, gs, pixelsize);
    Grid rgrid = build_grid(rframe, gr, ref->GetVideoInfo().ComponentSize());

    // A fully covered-weight-zero frame on either side contributes no
    // statistics; pass the source through unchanged.
    if (!(sgrid.weight_sum > 0.0) || !(rgrid.weight_sum > 0.0))
        return src;

    Stats ss = compute_stats(sgrid);
    Stats sr = compute_stats(rgrid);

    Mat3 A = transport_map(ss.cov, sr.cov);

    PVideoFrame dst = env->NewVideoFrameP(vi, &src);

    // Alpha is always copied verbatim.
    if (src_has_alpha)
    {
        env->BitBlt(dst->GetWritePtr(PLANAR_A), dst->GetPitch(PLANAR_A),
                    src->GetReadPtr(PLANAR_A), src->GetPitch(PLANAR_A),
                    src->GetRowSize(PLANAR_A), src->GetHeight(PLANAR_A));
    }

    const int maxcode = gs.maxcode;

    if (!src_is420)
    {
        // 4:4:4: fully transparent pixels keep their original YUV; all others
        // receive the per-pixel transformed color.
        BYTE* dY = dst->GetWritePtr(PLANAR_Y);
        BYTE* dU = dst->GetWritePtr(PLANAR_U);
        BYTE* dV = dst->GetWritePtr(PLANAR_V);
        const int dpY = dst->GetPitch(PLANAR_Y);
        const int dpU = dst->GetPitch(PLANAR_U);
        const int dpV = dst->GetPitch(PLANAR_V);
        const BYTE* sY = src->GetReadPtr(PLANAR_Y);
        const BYTE* sU = src->GetReadPtr(PLANAR_U);
        const BYTE* sV = src->GetReadPtr(PLANAR_V);
        const int spY = src->GetPitch(PLANAR_Y);
        const int spU = src->GetPitch(PLANAR_U);
        const int spV = src->GetPitch(PLANAR_V);

        for (int yy = 0; yy < gs.height; ++yy)
        {
            for (int xx = 0; xx < gs.width; ++xx)
            {
                const int idx = yy * gs.width + xx;
                if (sgrid.w[idx] <= 0.0)
                {
                    write_sample(dY + yy * dpY + xx * pixelsize, pixelsize,
                                 read_sample(sY + yy * spY + xx * pixelsize, pixelsize));
                    write_sample(dU + yy * dpU + xx * pixelsize, pixelsize,
                                 read_sample(sU + yy * spU + xx * pixelsize, pixelsize));
                    write_sample(dV + yy * dpV + xx * pixelsize, pixelsize,
                                 read_sample(sV + yy * spV + xx * pixelsize, pixelsize));
                    continue;
                }

                double x[3] = { sgrid.y[idx], sgrid.cb[idx], sgrid.cr[idx] };
                double diff[3] = { x[0] - ss.mu[0], x[1] - ss.mu[1], x[2] - ss.mu[2] };
                double mapped[3];
                for (int i = 0; i < 3; ++i)
                {
                    double lin = 0.0;
                    for (int k = 0; k < 3; ++k)
                        lin += atc(A, i, k) * diff[k];
                    double t = sr.mu[i] + lin;
                    mapped[i] = (1.0 - strength) * x[i] + strength * t;
                }

                write_sample(dY + yy * dpY + xx * pixelsize, pixelsize,
                             quantize(denorm_y(mapped[0], gs), maxcode));
                write_sample(dU + yy * dpU + xx * pixelsize, pixelsize,
                             quantize(denorm_c(mapped[1], gs), maxcode));
                write_sample(dV + yy * dpV + xx * pixelsize, pixelsize,
                             quantize(denorm_c(mapped[2], gs), maxcode));
            }
        }
    }
    else
    {
        // 4:2:0. Luma is quantized per luma pixel; transparent luma positions
        // keep their original code. Chroma is the source-alpha-weighted mean
        // of transformed per-luma colors over each 2x2 footprint, quantized
        // only once at the end.
        BYTE* dY = dst->GetWritePtr(PLANAR_Y);
        BYTE* dU = dst->GetWritePtr(PLANAR_U);
        BYTE* dV = dst->GetWritePtr(PLANAR_V);
        const int dpY = dst->GetPitch(PLANAR_Y);
        const int dpU = dst->GetPitch(PLANAR_U);
        const int dpV = dst->GetPitch(PLANAR_V);
        const BYTE* sY = src->GetReadPtr(PLANAR_Y);
        const int spY = src->GetPitch(PLANAR_Y);
        const BYTE* sU = src->GetReadPtr(PLANAR_U);
        const BYTE* sV = src->GetReadPtr(PLANAR_V);
        const int spU = src->GetPitch(PLANAR_U);
        const int spV = src->GetPitch(PLANAR_V);

        // Transformed luma-grid chroma (normalized), computed for every pixel.
        std::vector<double> tcb(gs.width * gs.height);
        std::vector<double> tcr(gs.width * gs.height);
        std::vector<double> ty(gs.width * gs.height);

        for (int yy = 0; yy < gs.height; ++yy)
        {
            for (int xx = 0; xx < gs.width; ++xx)
            {
                const int idx = yy * gs.width + xx;
                double x[3] = { sgrid.y[idx], sgrid.cb[idx], sgrid.cr[idx] };
                double diff[3] = { x[0] - ss.mu[0], x[1] - ss.mu[1], x[2] - ss.mu[2] };
                for (int i = 0; i < 3; ++i)
                {
                    double lin = 0.0;
                    for (int k = 0; k < 3; ++k)
                        lin += atc(A, i, k) * diff[k];
                    double t = sr.mu[i] + lin;
                    double z = (1.0 - strength) * x[i] + strength * t;
                    if (i == 0) ty[idx] = z;
                    else if (i == 1) tcb[idx] = z;
                    else tcr[idx] = z;
                }

                // Luma output: transparent position keeps the original value.
                if (sgrid.w[idx] <= 0.0)
                    write_sample(dY + yy * dpY + xx * pixelsize, pixelsize,
                                 read_sample(sY + yy * spY + xx * pixelsize, pixelsize));
                else
                    write_sample(dY + yy * dpY + xx * pixelsize, pixelsize,
                                 quantize(denorm_y(ty[idx], gs), maxcode));
            }
        }

        // Chroma footprints.
        for (int cy = 0; cy < gs.cheight; ++cy)
        {
            for (int cx = 0; cx < gs.cwidth; ++cx)
            {
                double accw = 0.0, accu = 0.0, accv = 0.0;
                for (int dy = 0; dy < 2; ++dy)
                {
                    const int yy = cy * 2 + dy;
                    if (yy >= gs.height)
                        break;
                    for (int dx = 0; dx < 2; ++dx)
                    {
                        const int xx = cx * 2 + dx;
                        if (xx >= gs.width)
                            break;
                        const int idx = yy * gs.width + xx;
                        const double w = sgrid.w[idx];
                        if (w <= 0.0)
                            continue;
                        accw += w;
                        accu += w * tcb[idx];
                        accv += w * tcr[idx];
                    }
                }

                if (accw <= 0.0)
                {
                    // Empty footprint: retain the original subsampled chroma.
                    write_sample(dU + cy * dpU + cx * pixelsize, pixelsize,
                                 read_sample(sU + cy * spU + cx * pixelsize, pixelsize));
                    write_sample(dV + cy * dpV + cx * pixelsize, pixelsize,
                                 read_sample(sV + cy * spV + cx * pixelsize, pixelsize));
                }
                else
                {
                    accu /= accw;
                    accv /= accw;
                    write_sample(dU + cy * dpU + cx * pixelsize, pixelsize,
                                 quantize(denorm_c(accu, gs), maxcode));
                    write_sample(dV + cy * dpV + cx * pixelsize, pixelsize,
                                 quantize(denorm_c(accv, gs), maxcode));
                }
            }
        }
    }

    return dst;
}

AVSValue __cdecl ColorMatch::Create(AVSValue args, void*, IScriptEnvironment* env)
{
    return new ColorMatch(args[0].AsClip(), args[1].AsClip(),
                          args[2].AsFloat(1.0), env);
}

extern const AVSFunction ColorMatch_filters[] = {
    { "ColorMatch", BUILTIN_FUNC_PREFIX, "cc[strength]f", ColorMatch::Create },
    { 0 }
};
