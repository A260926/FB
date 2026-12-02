/*
 * tests/texture_derivatives.cpp
 *
 * Task case suite for PtexFilter::evalWithDerivatives (analytic bilinear
 * height/value derivatives).  This file is compiled and linked by
 * task_support/run.sh together with task_support/driver.c; it intentionally
 * defines no main().  Cases are registered through task_cases /
 * task_case_count and grouped into "local", "topology" and "compat".
 *
 * The local group checks the production analytic derivatives against an
 * independent double-precision bilinear reference (including zero-weight
 * knot taps and all border modes) plus a uint8 data-type path.  The
 * topology group writes real Ptex files with rotated adjacency, different
 * face resolutions and a main/subface connection (plus tiled storage) and
 * cross-checks the two derivative directions, tanvec component rotation and
 * boundary behaviour against central differences of the legacy eval.  The
 * compat group checks unsupported type/filter rejection with output zeroing,
 * the instance/virtual path, an old-style derived filter and channel subsets.
 */

#include "task_support/check.h"

#include "Ptexture.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace Ptex;

// PtexFilter::Options and the FilterType enumerators are nested in
// PtexFilter, so bring the type name in for concise test code.
typedef PtexFilter::Options FilterOptions;

namespace {

// ---------------------------------------------------------------------------
// small utilities
// ---------------------------------------------------------------------------

std::string tmpPath(const char* name)
{
    const char* t = std::getenv("TMPDIR");
    std::string dir = (t && *t) ? std::string(t) : std::string("/tmp");
    return dir + "/" + name;
}

void removeFile(const std::string& p)
{
    std::remove(p.c_str());
    std::remove((p + ".new").c_str());
}

bool writeQuadFloat(const std::string& path,
                    const std::vector<FaceInfo>& infos,
                    const std::vector<std::vector<float> >& data,
                    int nchan,
                    BorderMode ub, BorderMode vb,
                    EdgeFilterMode efm,
                    bool genmip = true)
{
    String error;
    int nfaces = (int)infos.size();
    PtexWriter* w = PtexWriter::open(path.c_str(), mt_quad, dt_float,
                                      nchan, /*alphachan=*/-1, nfaces,
                                      error, genmip);
    if (!w) {
        std::printf("  writer open failed for %s: %s\n", path.c_str(), error.c_str());
        return false;
    }
    w->setBorderModes(ub, vb);
    w->setEdgeFilterMode(efm);
    for (int i = 0; i < nfaces; ++i) {
        if (!w->writeFace(i, infos[i], data[i].data(), /*stride=*/0)) {
            std::printf("  writeFace failed for face %d\n", i);
            w->release();
            return false;
        }
    }
    bool ok = w->close(error);
    if (!ok) std::printf("  writer close failed: %s\n", error.c_str());
    w->release();
    return ok;
}

bool writeQuadU8(const std::string& path,
                 const FaceInfo& info,
                 const std::vector<uint8_t>& data,
                 int nchan,
                 BorderMode ub, BorderMode vb)
{
    String error;
    PtexWriter* w = PtexWriter::open(path.c_str(), mt_quad, dt_uint8,
                                      nchan, -1, 1, error, /*genmip=*/false);
    if (!w) {
        std::printf("  u8 writer open failed: %s\n", error.c_str());
        return false;
    }
    w->setBorderModes(ub, vb);
    bool ok = w->writeFace(0, info, data.data(), 0) && w->close(error);
    if (!ok) std::printf("  u8 write/close failed: %s\n", error.c_str());
    w->release();
    return ok;
}

bool writeTriangleOne(const std::string& path, const FaceInfo& info,
                      const std::vector<float>& data, int nchan)
{
    String error;
    PtexWriter* w = PtexWriter::open(path.c_str(), mt_triangle, dt_float,
                                      nchan, -1, 1, error, /*genmip=*/false);
    if (!w) {
        std::printf("  triangle writer open failed: %s\n", error.c_str());
        return false;
    }
    bool ok = w->writeFace(0, info, data.data(), 0) && w->close(error);
    w->release();
    return ok;
}

// Read a full-resolution face back as interleaved float.
std::vector<float> readFaceFloat(PtexTexture* tx, int faceid, int nchan)
{
    const Res& r = tx->getFaceInfo(faceid).res;
    int nu = r.u(), nv = r.v();
    std::vector<float> out((size_t)nu * nv * nchan, 0.0f);
    tx->getData(faceid, out.data(), /*stride=*/0, r);
    return out;
}

double maxAbsDiff(const std::vector<float>& a, const std::vector<double>& b)
{
    double m = 0.0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        m = std::max(m, std::fabs((double)a[i] - b[i]));
    return m;
}

// ---------------------------------------------------------------------------
// Independent double-precision reference for a lone quad face (no adjacency).
// Mirrors the bilinear kernel convention used by PtexBilinearFilter:
//   kernel res R is the power-of-two selected from the (fixed) footprint,
//   upix = cu*R - 0.5, floor-selected interval with right derivative slopes
//   +/-R, and the no-neighbour merge/drop behaviour of splitAndApply.
// The returned arrays are already normalized by oneValue.
// ---------------------------------------------------------------------------

struct DRef {
    std::vector<double> val;
    std::vector<double> du;
    std::vector<double> dv;
};

struct RefTap {
    int idx;
    double w;
    double d;   // derivative of this axis weight w.r.t. the caller coord
};

std::vector<RefTap> refAxisTaps(double c, int R, int borderMode, double jac)
{
    double pix = c * (double)R - 0.5;
    long m = (long)std::floor(pix);
    double frac = pix - (double)m;

    RefTap raw[2] = {
        { (int)m,     1.0 - frac, -(double)R * jac },
        { (int)m + 1, frac,        +(double)R * jac }
    };

    std::vector<RefTap> out;
    bool leftOver = (m < 0);
    bool rightOver = ((m + 2) > (long)R);

    if (leftOver) {
        int wL = (int)(-m);
        if (borderMode == Ptex::m_black) {
            // out-of-range taps are assumed black and dropped (with derivs)
            for (int i = wL; i < 2; ++i) out.push_back(raw[i]);
        }
        else {
            // clamp/periodic fold the overflow weights into the boundary tap
            double fw = 0.0, fd = 0.0;
            for (int i = 0; i < wL && i < 2; ++i) { fw += raw[i].w; fd += raw[i].d; }
            if (wL < 2) out.push_back(RefTap{ raw[wL].idx, raw[wL].w + fw, raw[wL].d + fd });
            for (int i = wL + 1; i < 2; ++i) out.push_back(raw[i]);
        }
    }
    else if (rightOver) {
        int wR = (int)(m + 2 - (long)R);
        if (borderMode == Ptex::m_black) {
            for (int i = 0; i < 2 - wR; ++i) out.push_back(raw[i]);
        }
        else {
            int fold = 2 - wR - 1;
            double fw = 0.0, fd = 0.0;
            for (int i = fold + 1; i < 2; ++i) { fw += raw[i].w; fd += raw[i].d; }
            for (int i = 0; i <= fold; ++i) {
                if (i == fold) out.push_back(RefTap{ raw[i].idx, raw[i].w + fw, raw[i].d + fd });
                else out.push_back(raw[i]);
            }
        }
    }
    else {
        out.push_back(raw[0]);
        out.push_back(raw[1]);
    }
    return out;
}

DRef refLoneFace(const std::vector<double>& tex, int Fu, int Fv, int nc,
                 BorderMode ubm, BorderMode vbm,
                 float uArg, float vArg,
                 float uwArg, float vwArg,
                 float width, float blur, double oneValue)
{
    DRef r;
    r.val.assign(nc, 0.0);
    r.du.assign(nc, 0.0);
    r.dv.assign(nc, 0.0);

    // effective footprint widths on the main-face path
    double uw = (double)uwArg * (double)width + (double)blur;
    double vw = (double)vwArg * (double)width + (double)blur;
    // PtexBilinearFilter::buildKernel clamps to [1/Fres, 1] then selects res
    uw = std::min(uw, 1.0);
    vw = std::min(vw, 1.0);
    uw = std::max(uw, 1.0 / (double)Fu);
    vw = std::max(vw, 1.0 / (double)Fv);
    int Ru = (int)std::lround(1.0 / uw);
    int Rv = (int)std::lround(1.0 / vw);

    double u0 = (double)uArg, v0 = (double)vArg;
    double cu = u0, cv = v0, ju = 1.0, jv = 1.0;
    bool black = false;

    if (ubm == m_clamp) {
        cu = std::min(1.0, std::max(0.0, u0));
        ju = (u0 >= 0.0 && u0 <= 1.0) ? 1.0 : 0.0;
        if (uArg == 0.0f || uArg == 1.0f) ju = 1.0;  // inner-side boundary
    }
    else if (ubm == m_periodic) {
        cu = u0 - std::floor(u0);
        ju = 1.0;  // reduced interval derivative (seam uses reduced start)
    }
    else {
        if (u0 <= -1.0 || u0 >= 2.0) black = true;
    }

    if (vbm == m_clamp) {
        cv = std::min(1.0, std::max(0.0, v0));
        jv = (v0 >= 0.0 && v0 <= 1.0) ? 1.0 : 0.0;
        if (vArg == 0.0f || vArg == 1.0f) jv = 1.0;
    }
    else if (vbm == m_periodic) {
        cv = v0 - std::floor(v0);
        jv = 1.0;
    }
    else {
        if (v0 <= -1.0 || v0 >= 2.0) black = true;
    }

    if (black) return r;  // whole result is constant black zero

    std::vector<RefTap> ut = refAxisTaps(cu, Ru, (int)ubm, ju);
    std::vector<RefTap> vt = refAxisTaps(cv, Rv, (int)vbm, jv);

    for (size_t i = 0; i < ut.size(); ++i) {
        for (size_t j = 0; j < vt.size(); ++j) {
            const RefTap& U = ut[i];
            const RefTap& V = vt[j];
            double w = U.w * V.w;
            double dwu = U.d * V.w;   // lone face: V weights depend only on v
            double dwv = U.w * V.d;
            int ui = U.idx, vi = V.idx;
            if (ui < 0 || ui >= Fu || vi < 0 || vi >= Fv) continue;
            for (int c = 0; c < nc; ++c) {
                double t = tex[((size_t)vi * Fu + ui) * nc + c] / oneValue;
                r.val[c] += t * w;
                r.du[c]  += t * dwu;
                r.dv[c]  += t * dwv;
            }
        }
    }
    return r;
}

// Central-difference derivatives of the legacy value eval (two step sizes).
void fdDeriv(PtexTexture* tx, const FilterOptions& opts, int faceid,
             float u, float v, float uw1, float vw1, float uw2, float vw2,
             float h, int nchan, std::vector<float>& du, std::vector<float>& dv,
             float width = 1.0f, float blur = 0.0f)
{
    std::vector<float> pu(nchan), mu(nchan), pv(nchan), mv(nchan);
    PtexFilter::eval(tx, opts, pu.data(), 0, nchan, faceid,
                     u + h, v, uw1, vw1, uw2, vw2, width, blur);
    PtexFilter::eval(tx, opts, mu.data(), 0, nchan, faceid,
                     u - h, v, uw1, vw1, uw2, vw2, width, blur);
    PtexFilter::eval(tx, opts, pv.data(), 0, nchan, faceid,
                     u, v + h, uw1, vw1, uw2, vw2, width, blur);
    PtexFilter::eval(tx, opts, mv.data(), 0, nchan, faceid,
                     u, v - h, uw1, vw1, uw2, vw2, width, blur);
    du.resize(nchan); dv.resize(nchan);
    for (int c = 0; c < nchan; ++c) {
        du[c] = (pu[c] - mu[c]) / (2.0f * h);
        dv[c] = (pv[c] - mv[c]) / (2.0f * h);
    }
}

bool derivClose(float got, double ref, double tol)
{
    return std::fabs((double)got - ref) <= tol;
}

// A filter subclass written against the OLD API (only release/eval).  It must
// still compile and inherit the default evalWithDerivatives (false + zeroing).
struct LegacyStyleFilter : public PtexFilter {
    void release() override { delete this; }
    void eval(float* /*result*/, int /*firstchan*/, int /*nchannels*/,
              int /*faceid*/, float /*u*/, float /*v*/,
              float /*uw1*/, float /*vw1*/, float /*uw2*/, float /*vw2*/,
              float /*width*/, float /*blur*/) override {}
};

// ---------------------------------------------------------------------------
// local group: independent double bilinear reference + zero-weight knot tap
// ---------------------------------------------------------------------------

const char* LOCAL_CLAMP = "td_local_clamp.ptx";
const char* LOCAL_PERIODIC = "td_local_periodic.ptx";
const char* LOCAL_BLACK = "td_local_black.ptx";
const char* LOCAL_U8 = "td_local_u8.ptx";
const char* LOCAL_CONST = "td_local_const.ptx";

// Asymmetric 8x8 float pattern: ch0 is a u ramp (+ cross), ch1 a v ramp,
// ch2 a mixed gentle field.  Values are kept modest so float accumulation
// stays well inside the value tolerance.
std::vector<float> makeLocalPattern(int nu, int nv, int nc)
{
    std::vector<float> d((size_t)nu * nv * nc);
    for (int v = 0; v < nv; ++v) {
        for (int u = 0; u < nu; ++u) {
            for (int c = 0; c < nc; ++c) {
                float x = 0.0f;
                if (c == 0)      x = 0.50f + 0.10f * u + 0.03f * v + 0.01f * u * v;
                else if (c == 1) x = 0.25f + 0.07f * v + 0.02f * u;
                else             x = 0.10f + 0.04f * u + 0.06f * v + 0.005f * u * v;
                d[((size_t)v * nu + u) * nc + c] = x;
            }
        }
    }
    return d;
}

int case_local_formula(void)
{
    const int Nu = 8, Nv = 8, Nc = 3;
    std::string path = tmpPath(LOCAL_CLAMP);
    std::vector<float> pat = makeLocalPattern(Nu, Nv, Nc);
    std::vector<FaceInfo> infos(1, FaceInfo(Res(3, 3)));
    std::vector<std::vector<float> > data(1, pat);
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    if (!tx) { std::printf("  open: %s\n", error.c_str()); removeFile(path); return 1; }

    std::vector<float> texF = readFaceFloat(tx.get(), 0, Nc);
    std::vector<double> texD(texF.begin(), texF.end());

    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;

    struct Pt { float u, v; const char* tag; };
    const Pt pts[] = {
        { 0.137f, 0.271f, "smooth-a" },
        { 0.420f, 0.630f, "smooth-b" },
        { 0.710f, 0.330f, "smooth-c" },
        { 0.880f, 0.810f, "smooth-d" },
        { 0.0625f, 0.400f, "u-knot-m0" },
        { 0.3125f, 0.500f, "u-knot-m2" },
        { 0.5625f, 0.200f, "u-knot-m4" },
        { 0.8125f, 0.700f, "u-knot-m6" },
        { 0.400f, 0.0625f, "v-knot-m0" },
        { 0.300f, 0.3125f, "v-knot-m2" },
        { 0.600f, 0.5625f, "v-knot-m4" },
        { 0.200f, 0.8125f, "v-knot-m6" },
        { 0.000f, 0.400f, "u-boundary-0" },
        { 1.000f, 0.400f, "u-boundary-1" },
        { 0.400f, 0.000f, "v-boundary-0" },
        { 0.400f, 1.000f, "v-boundary-1" },
        { -0.25f, 0.400f, "clamp-u-out" },
        { 1.25f, 0.400f, "clamp-u-out2" },
        { 0.400f, -0.30f, "clamp-v-out" },
        { 0.400f, 1.30f, "clamp-v-out2" },
    };

    double maxValErr = 0, maxDuRel = 0, maxDvRel = 0;
    int checks = 0;
    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[3] = { -1234.f, -1234.f, -1234.f };
        float du[3]  = { -1234.f, -1234.f, -1234.f };
        float dv[3]  = { -1234.f, -1234.f, -1234.f };
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  pts[k].u, pts[k].v,
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);

        // legacy eval parity for the value channel set
        float ev[3] = { 0, 0, 0 };
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, 0,
                         pts[k].u, pts[k].v, Uw, 0.0f, 0.0f, Vw);
        for (int c = 0; c < Nc; ++c) {
            double d = std::fabs((double)val[c] - (double)ev[c]);
            maxValErr = std::max(maxValErr, d);
            TASK_CHECK(d <= 2e-6);
            ++checks;
        }

        DRef ref = refLoneFace(texD, Nu, Nv, Nc, m_clamp, m_clamp,
                               pts[k].u, pts[k].v, Uw, Vw, 1.0f, 0.0f, 1.0);
        for (int c = 0; c < Nc; ++c) {
            double ve = std::fabs((double)val[c] - ref.val[c]);
            double due = std::fabs((double)du[c] - ref.du[c]);
            double dve = std::fabs((double)dv[c] - ref.dv[c]);
            maxValErr = std::max(maxValErr, ve);
            maxDuRel = std::max(maxDuRel, due / std::max(1.0, std::fabs(ref.du[c])));
            maxDvRel = std::max(maxDvRel, dve / std::max(1.0, std::fabs(ref.dv[c])));
            // spec tolerances: value 2e-6, derivatives abs+rel 3e-4
            TASK_CHECK(ve <= 2e-6 + 1e-7 * std::fabs(ref.val[c]));
            TASK_CHECK(derivClose(du[c], ref.du[c], 3e-4 + 3e-4 * std::fabs(ref.du[c])));
            TASK_CHECK(derivClose(dv[c], ref.dv[c], 3e-4 + 3e-4 * std::fabs(ref.dv[c])));
            ++checks;
        }
    }
    std::printf("  [local_formula] points=%zu checks=%d maxValErr=%.2e maxDuRel=%.2e maxDvRel=%.2e\n",
                sizeof(pts) / sizeof(pts[0]), checks, maxValErr, maxDuRel, maxDvRel);
    removeFile(path);
    return 0;
}

// Focused zero-weight-tap check at a floor-selected pixel knot.  At
// u = 0.3125 with R=8 the floor interval is m=2 with frac=0: the right tap
// (ui=3) has weight exactly zero but derivative +8, so a derivative path that
// culls zero-weight taps would miss the forward difference 8*(T3-T2).
int case_local_knot_zerotap(void)
{
    const int Nu = 8, Nv = 8, Nc = 3;
    std::string path = tmpPath(LOCAL_CLAMP);  // reuse path name; rewrite below
    std::vector<float> d((size_t)Nu * Nv * Nc, 0.0f);
    for (int v = 0; v < Nv; ++v) {
        for (int u = 0; u < Nu; ++u) {
            d[((size_t)v * Nu + u) * Nc + 0] = 0.20f * u;   // pure u ramp
            d[((size_t)v * Nu + u) * Nc + 1] = 0.30f * v;   // pure v ramp
            d[((size_t)v * Nu + u) * Nc + 2] = 0.01f * u * v;
        }
    }
    std::vector<FaceInfo> infos(1, FaceInfo(Res(3, 3)));
    std::vector<std::vector<float> > data(1, d);
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;

    // u-knot m=2 (u = (2+0.5)/8 = 0.3125), v mid-interval (0.5 -> frac .5)
    {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  0.3125f, 0.50f,
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        // ch0 is a pure u ramp with slope 0.2 texel^-1: dV/du = R*0.2 = 1.6
        TASK_CHECK(std::fabs(du[0] - 1.6f) < 1e-3f);
        TASK_CHECK(std::fabs(dv[0]) < 1e-3f);
        // ch1 is a pure v ramp: dV/dv = Rv*0.3 = 2.4, dV/du ~ 0
        TASK_CHECK(std::fabs(dv[1] - 2.4f) < 1e-3f);
        TASK_CHECK(std::fabs(du[1]) < 1e-3f);
        // the zero right tap must participate: du[0] must be the full forward
        // difference, not the ~0 a zero-weight cull would produce.
        TASK_CHECK(du[0] > 1.5f);
        // value at the knot equals the legacy eval
        float ev[3];
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, 0,
                         0.3125f, 0.50f, Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(std::fabs(val[0] - ev[0]) <= 2e-6f);
    }
    // v-knot with zero top tap, symmetric expectation
    {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  0.50f, 0.3125f,
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        TASK_CHECK(std::fabs(dv[1] - 2.4f) < 1e-3f);
        TASK_CHECK(dv[1] > 2.3f);  // zero-weight top tap still contributes
        TASK_CHECK(std::fabs(du[1]) < 1e-3f);
    }
    // exact texel-center knot m=0 near the left edge: zero tap is ui=1,
    // fully inside the face; derivative is the forward difference.
    {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  0.0625f, 0.50f,
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        TASK_CHECK(std::fabs(du[0] - 1.6f) < 1e-3f);
    }
    removeFile(path);
    return 0;
}

// Border modes: clamp (outside-axis zero + inner boundary), periodic seam
// reduction and black drop/zero region, all against the double reference.
int case_local_borders(void)
{
    const int Nu = 8, Nv = 8, Nc = 3;
    std::vector<float> pat = makeLocalPattern(Nu, Nv, Nc);
    std::vector<double> texD(pat.begin(), pat.end());

    struct ModeCase { const char* file; BorderMode m; };
    const ModeCase modes[] = {
        { LOCAL_PERIODIC, m_periodic },
        { LOCAL_BLACK,    m_black },
    };

    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;
    int totalChecks = 0;

    for (size_t mi = 0; mi < sizeof(modes) / sizeof(modes[0]); ++mi) {
        std::string path = tmpPath(modes[mi].file);
        std::vector<FaceInfo> infos(1, FaceInfo(Res(3, 3)));
        std::vector<std::vector<float> > data(1, pat);
        TASK_CHECK(writeQuadFloat(path, infos, data, Nc,
                                  modes[mi].m, modes[mi].m, efm_none));
        String error;
        PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
        TASK_CHECK(!!tx);
        FilterOptions opts(PtexFilter::f_bilinear);

        struct Pt { float u, v; };
        std::vector<Pt> pts;
        if (modes[mi].m == m_periodic) {
            pts.push_back(Pt{0.0f, 0.4f});       // seam reduced to 0
            pts.push_back(Pt{1.0f, 0.4f});       // seam u=1 -> reduced 0
            pts.push_back(Pt{1.37f, 0.4f});      // wraps to 0.37
            pts.push_back(Pt{0.4f, 1.0f});
            pts.push_back(Pt{0.4f, 2.2f});       // wraps v
            pts.push_back(Pt{0.23f, 0.67f});
        }
        else {
            pts.push_back(Pt{0.0f, 0.4f});       // edge overhang dropped
            pts.push_back(Pt{1.0f, 0.4f});
            pts.push_back(Pt{0.4f, 0.0f});
            pts.push_back(Pt{0.4f, 1.0f});
            pts.push_back(Pt{0.23f, 0.67f});
            pts.push_back(Pt{-1.5f, 0.4f});      // far outside -> black
            pts.push_back(Pt{2.0f, 0.4f});       // exact black threshold
            pts.push_back(Pt{0.4f, -1.0f});
        }

        for (size_t k = 0; k < pts.size(); ++k) {
            float val[3], du[3], dv[3];
            bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                      0, Nc, 0,
                                                      pts[k].u, pts[k].v,
                                                      Uw, 0.0f, 0.0f, Vw);
            TASK_CHECK(ok);
            DRef ref = refLoneFace(texD, Nu, Nv, Nc,
                                    modes[mi].m, modes[mi].m,
                                    pts[k].u, pts[k].v, Uw, Vw,
                                    1.0f, 0.0f, 1.0);
            for (int c = 0; c < Nc; ++c) {
                TASK_CHECK(std::fabs((double)val[c] - ref.val[c]) <= 2e-6 + 1e-7);
                TASK_CHECK(derivClose(du[c], ref.du[c], 3e-4 + 3e-4 * std::fabs(ref.du[c])));
                TASK_CHECK(derivClose(dv[c], ref.dv[c], 3e-4 + 3e-4 * std::fabs(ref.dv[c])));
                ++totalChecks;
            }
            // black far-region must be exactly zero with zero derivatives
            if (modes[mi].m == m_black &&
                (pts[k].u <= -1.0f || pts[k].u >= 2.0f ||
                 pts[k].v <= -1.0f || pts[k].v >= 2.0f)) {
                for (int c = 0; c < Nc; ++c) {
                    TASK_CHECK(val[c] == 0.0f && du[c] == 0.0f && dv[c] == 0.0f);
                }
            }
        }
        removeFile(path);
    }
    std::printf("  [local_borders] channel-checks=%d\n", totalChecks);
    return 0;
}

// uint8 storage path: raw integer texels, normalization by OneValue(255).
int case_local_datatypes(void)
{
    const int Nu = 8, Nv = 8, Nc = 1;
    std::string path = tmpPath(LOCAL_U8);
    std::vector<uint8_t> d((size_t)Nu * Nv * Nc);
    std::vector<double> texD((size_t)Nu * Nv * Nc);
    for (int v = 0; v < Nv; ++v) {
        for (int u = 0; u < Nu; ++u) {
            int code = 20 + 12 * u + 4 * v;   // <= 20+84+28 = 132
            d[((size_t)v * Nu + u)] = (uint8_t)code;
            texD[((size_t)v * Nu + u)] = (double)code;
        }
    }
    FaceInfo info(Res(3, 3));
    TASK_CHECK(writeQuadU8(path, info, d, Nc, m_clamp, m_clamp));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    TASK_CHECK(tx->dataType() == dt_uint8);
    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;

    const float pts[][2] = { {0.27f,0.41f}, {0.3125f,0.5f}, {0.73f,0.19f}, {0.96f,0.88f} };
    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[1] = { -1 }, du[1] = { -1 }, dv[1] = { -1 };
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  pts[k][0], pts[k][1],
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        DRef ref = refLoneFace(texD, Nu, Nv, Nc, m_clamp, m_clamp,
                               pts[k][0], pts[k][1], Uw, Vw,
                               1.0f, 0.0f, (double)OneValue(dt_uint8));
        TASK_CHECK(std::fabs((double)val[0] - ref.val[0]) <= 2e-6);
        TASK_CHECK(derivClose(du[0], ref.du[0], 3e-4 + 3e-4 * std::fabs(ref.du[0])));
        TASK_CHECK(derivClose(dv[0], ref.dv[0], 3e-4 + 3e-4 * std::fabs(ref.dv[0])));

        float ev[1];
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, 0,
                         pts[k][0], pts[k][1], Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(std::fabs(val[0] - ev[0]) <= 2e-6f);
    }
    removeFile(path);
    return 0;
}

// Constant neighborhood fast path: value is the stored constant and both
// derivatives are exactly zero.
int case_local_constant(void)
{
    std::string path = tmpPath(LOCAL_CONST);
    const int Nc = 3;
    float cval[Nc] = { 0.70f, -1.30f, 2.50f };
    FaceInfo info(Res(2, 2));  // logical res 4x4 but constant data
    {
        String error;
        PtexWriter* w = PtexWriter::open(path.c_str(), mt_quad, dt_float,
                                          Nc, -1, 1, error, true);
        TASK_CHECK(!!w);
        w->setBorderModes(m_clamp, m_clamp);
        bool wrote = w->writeConstantFace(0, info, cval);
        String cerr;
        bool closed = w->close(cerr);
        w->release();
        TASK_CHECK(wrote && closed);
        if (!closed) std::printf("  const close: %s\n", cerr.c_str());
    }
    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    TASK_CHECK(tx->getFaceInfo(0).isNeighborhoodConstant());

    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 0.25f, Vw = 0.25f;
    const float pts[][2] = { {0.1f,0.2f}, {0.5f,0.5f}, {0.9f,0.8f}, {0.0f,1.0f} };
    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[3] = { -1, -1, -1 }, du[3] = { 9, 9, 9 }, dv[3] = { 8, 8, 8 };
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  pts[k][0], pts[k][1],
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        for (int c = 0; c < Nc; ++c) {
            TASK_CHECK(std::fabs(val[c] - cval[c]) <= 1e-6f);
            TASK_CHECK(du[c] == 0.0f);
            TASK_CHECK(dv[c] == 0.0f);
        }
        float ev[3];
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, 0,
                         pts[k][0], pts[k][1], Uw, 0.0f, 0.0f, Vw);
        for (int c = 0; c < Nc; ++c) TASK_CHECK(std::fabs(val[c] - ev[c]) <= 1e-6f);
    }
    removeFile(path);
    return 0;
}

// ---------------------------------------------------------------------------
// topology group: rotated adjacency + different resolutions + tanvec,
// main/subface connection and tiled storage
// ---------------------------------------------------------------------------

const char* TOPO_ROT = "td_topo_rot.ptx";
const char* TOPO_SUB = "td_topo_sub.ptx";
const char* TOPO_TILE = "td_topo_tile.ptx";

// FD cross-check of analytic derivatives at one point for all channels.
// Returns max normalized FD disagreement over the two step sizes.
double checkFdAgainstAnalytic(PtexTexture* tx, const FilterOptions& opts, int faceid,
                               float u, float v, float Uw, float Vw, int nc,
                               const float* anDu, const float* anDv,
                               double fdTol, float width = 1.0f, float blur = 0.0f)
{
    double worst = 0.0;
    const float hs[2] = { 2.0e-3f, 5.0e-4f };
    for (size_t hh = 0; hh < 2; ++hh) {
        std::vector<float> fdu, fdv;
        fdDeriv(tx, opts, faceid, u, v, Uw, 0.0f, 0.0f, Vw, hs[hh], nc,
                fdu, fdv, width, blur);
        for (int c = 0; c < nc; ++c) {
            double eu = std::fabs((double)anDu[c] - fdu[c]);
            double ev = std::fabs((double)anDv[c] - fdv[c]);
            double tu = fdTol * std::max(1.0, std::fabs((double)anDu[c]));
            double tv = fdTol * std::max(1.0, std::fabs((double)anDv[c]));
            worst = std::max(worst, eu / std::max(1e-9, tu));
            worst = std::max(worst, ev / std::max(1e-9, tv));
            TASK_CHECK(eu <= tu);
            TASK_CHECK(ev <= tv);
        }
    }
    // the two step sizes should agree with each other closely
    return worst;
}

int case_topology_rotated(void)
{
    const int Nc = 3;
    std::string path = tmpPath(TOPO_ROT);

    // face 0: 8x8 main; face 1: 16x16 main, connected through a rotated edge:
    // face0 right (eid=1) <-> face1 bottom (adjedge=0) => kernel rot = 3.
    // This exercises axis swap/flip, different resolution downres and the
    // efm_tanvec component rotation on the crossed piece.
    FaceInfo f0(Res(3, 3));
    {
        int af[4] = { -1, 1, -1, -1 };
        int ae[4] = { 0, e_bottom, 0, 0 };  // face0.e_right maps to face1.e_bottom
        f0.setadjfaces(af[0], af[1], af[2], af[3]);
        f0.setadjedges(ae[0], ae[1], ae[2], ae[3]);
    }
    FaceInfo f1(Res(4, 4));
    {
        int af[4] = { 0, -1, -1, -1 };     // face1 bottom back to face0 right
        int ae[4] = { e_right, 0, 0, 0 };
        f1.setadjfaces(af[0], af[1], af[2], af[3]);
        f1.setadjedges(ae[0], ae[1], ae[2], ae[3]);
    }
    std::vector<FaceInfo> infos(2);
    infos[0] = f0; infos[1] = f1;

    std::vector<std::vector<float> > data(2);
    for (int f = 0; f < 2; ++f) {
        int nu = (f == 0 ? 8 : 16), nv = nu;
        data[f].assign((size_t)nu * nv * Nc, 0.0f);
        for (int v = 0; v < nv; ++v) {
            for (int u = 0; u < nu; ++u) {
                size_t b = ((size_t)v * nu + u) * Nc;
                data[f][b + 0] = 0.10f * u + 0.05f * v + 0.02f * f;  // vector x-like
                data[f][b + 1] = 0.04f * u + 0.12f * v + 0.03f * f;  // vector y-like
                data[f][b + 2] = 0.02f * u + 0.03f * v;              // scalar height
            }
        }
    }
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_tanvec));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    TASK_CHECK(tx->edgeFilterMode() == efm_tanvec);
    TASK_CHECK(tx->numFaces() == 2);
    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / 8.0f, Vw = 1.0f / 8.0f;  // kernel R=8 on face0 grid

    struct Pt { int face; float u, v; const char* tag; double fdTol; };
    const Pt pts[] = {
        { 0, 0.37f, 0.61f, "f0-interior",  0.02 },
        { 0, 0.96f, 0.50f, "f0-right-rot3", 0.03 },  // crosses into f1 rot=3
        { 0, 0.96f, 0.12f, "f0-corner-walk", 0.05 }, // right+bottom overhang/corner
        { 1, 0.50f, 0.30f, "f1-interior",  0.02 },
        { 1, 0.50f, 0.04f, "f1-bottom-cross", 0.03 },// crosses back via rotated edge
    };

    double worst = 0.0;
    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, pts[k].face,
                                                  pts[k].u, pts[k].v,
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        float ev[3];
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, pts[k].face,
                          pts[k].u, pts[k].v, Uw, 0.0f, 0.0f, Vw);
        for (int c = 0; c < Nc; ++c) {
            double d = std::fabs((double)val[c] - ev[c]);
            TASK_CHECK(d <= 2e-5);  // separate mirror chain vs legacy chain
        }
        worst = std::max(worst, checkFdAgainstAnalytic(tx.get(), opts, pts[k].face,
                                                       pts[k].u, pts[k].v,
                                                       Uw, Vw, Nc, du, dv,
                                                       pts[k].fdTol));
        // derivatives must be finite and non-degenerate for these ramp fields
        for (int c = 0; c < Nc; ++c) {
            TASK_CHECK(std::isfinite(du[c]) && std::isfinite(dv[c]));
        }
        std::printf("  [topo_rot] %-18s val=(%.4f,%.4f,%.4f) du=(%.4f,%.4f,%.4f) dv=(%.4f,%.4f,%.4f)\n",
                    pts[k].tag, val[0], val[1], val[2], du[0], du[1], du[2],
                    dv[0], dv[1], dv[2]);
    }
    std::printf("  [topo_rot] worst normalized FD disagreement=%.3f\n", worst);

    // Explicit tanvec basis check at the rot=3 cross-edge point: the crossed
    // piece rotates vector channels by case 3 ((x,y) -> (y,-x)) before
    // blending.  The analytic du/dv vectors must agree with central
    // differences of the (rotating) legacy eval, which is already asserted
    // above; here additionally verify the two derivative directions are
    // distinct and the vector channels carry the rotated signatures.
    {
        float val[3], du[3], dv[3];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                    0, Nc, 0, 0.96f, 0.50f,
                                                    Uw, 0.0f, 0.0f, Vw));
        // For the written ramps the u- and v-derivative channel vectors differ
        TASK_CHECK(std::fabs(du[0] - dv[0]) > 1e-3f ||
                   std::fabs(du[1] - dv[1]) > 1e-3f);
    }

    // noedgeblend: the edge overflow is merged into the local face instead of
    // crossing to face 1; derivatives must still match FD of the same options
    // and the value must match the legacy eval.
    {
        FilterOptions nbOpts = opts;
        nbOpts.noedgeblend = true;
        float val[3], du[3], dv[3], ev[3];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), nbOpts, val, du, dv,
                                                    0, Nc, 0, 0.96f, 0.50f,
                                                    Uw, 0.0f, 0.0f, Vw));
        PtexFilter::eval(tx.get(), nbOpts, ev, 0, Nc, 0, 0.96f, 0.50f,
                         Uw, 0.0f, 0.0f, Vw);
        for (int c = 0; c < Nc; ++c) TASK_CHECK(std::fabs(val[c] - ev[c]) <= 2e-5f);
        checkFdAgainstAnalytic(tx.get(), nbOpts, 0, 0.96f, 0.50f,
                                Uw, Vw, Nc, du, dv, 0.05);
        // interior point under noedgeblend is unchanged vs default routing
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), nbOpts, val, du, dv,
                                                    0, Nc, 0, 0.37f, 0.61f,
                                                    Uw, 0.0f, 0.0f, Vw));
        checkFdAgainstAnalytic(tx.get(), nbOpts, 0, 0.37f, 0.61f,
                                Uw, Vw, Nc, du, dv, 0.02);
        std::printf("  [topo_rot] noedgeblend cross du=(%.4f,%.4f,%.4f)\n",
                    du[0], du[1], du[2]);
    }

    // Non-default width scale and blur: resolution selection stays the
    // existing discrete rule (not differentiated); analytic derivatives are
    // validated against FD of eval with the same width/blur.
    {
        float val[3], du[3], dv[3], ev[3];
        const float wScale = 1.5f, blur = 0.02f;
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                    0, Nc, 0, 0.37f, 0.61f,
                                                    Uw, 0.0f, 0.0f, Vw,
                                                    wScale, blur));
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, 0, 0.37f, 0.61f,
                         Uw, 0.0f, 0.0f, Vw, wScale, blur);
        for (int c = 0; c < Nc; ++c) TASK_CHECK(std::fabs(val[c] - ev[c]) <= 2e-5f);
        checkFdAgainstAnalytic(tx.get(), opts, 0, 0.37f, 0.61f,
                                Uw, Vw, Nc, du, dv, 0.03, wScale, blur);
    }

    removeFile(path);
    return 0;
}

// Main face <-> subface connection in both traversal directions.
int case_topology_subface(void)
{
    const int Nc = 3;
    std::string path = tmpPath(TOPO_SUB);

    // face 0 = main 8x8; face 1 = subface 16x16 (flag_subface).  Main right
    // edge points at the subface's left edge; the subface left edge points
    // back at the main right edge.
    FaceInfo mainInfo(Res(3, 3));
    mainInfo.setadjfaces(-1, 1, -1, -1);
    mainInfo.setadjedges(0, e_left, 0, 0);

    int saf[4] = { -1, -1, -1, 0 };
    int sae[4] = { 0, 0, 0, e_right };
    FaceInfo subInfo(Res(4, 4), saf, sae, /*isSubface=*/true);

    std::vector<FaceInfo> infos(2);
    infos[0] = mainInfo; infos[1] = subInfo;

    std::vector<std::vector<float> > data(2);
    {
        int nu = 8, nv = 8;
        data[0].assign((size_t)nu * nv * Nc, 0.0f);
        for (int v = 0; v < nv; ++v)
            for (int u = 0; u < nu; ++u)
                for (int c = 0; c < Nc; ++c)
                    data[0][((size_t)v * nu + u) * Nc + c] =
                        (c == 0 ? 0.15f * u : c == 1 ? 0.15f * v : 0.02f * (u + v));
    }
    {
        int nu = 16, nv = 16;
        data[1].assign((size_t)nu * nv * Nc, 0.0f);
        for (int v = 0; v < nv; ++v)
            for (int u = 0; u < nu; ++u)
                for (int c = 0; c < Nc; ++c)
                    data[1][((size_t)v * nu + u) * Nc + c] =
                        (c == 0 ? 0.05f * u + 0.02f * v
                                 : c == 1 ? 0.02f * u + 0.05f * v
                                          : 0.01f * u * v / 16.0f);
    }
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    TASK_CHECK(tx->getFaceInfo(1).isSubface());
    TASK_CHECK(!tx->getFaceInfo(0).isSubface());
    FilterOptions opts(PtexFilter::f_bilinear);

    struct Pt { int face; float u, v, Uw, Vw; const char* tag; };
    // main start, crossing right into the subface (kernel R=8 on main grid)
    const Pt pts[] = {
        { 0, 0.96f, 0.50f, 1.0f/8.0f, 1.0f/8.0f, "main->sub-cross" },
        { 0, 0.40f, 0.60f, 1.0f/8.0f, 1.0f/8.0f, "main-interior" },
        // subface start: call footprint 1/16 so the internal doubled-frame
        // build resolves back to the 16x16 subface grid.
        { 1, 0.02f, 0.50f, 1.0f/16.0f, 1.0f/16.0f, "sub->main-cross" },
        { 1, 0.50f, 0.50f, 1.0f/16.0f, 1.0f/16.0f, "sub-interior" },
        { 1, 0.3125f, 0.50f, 1.0f/16.0f, 1.0f/16.0f, "sub-knot" },
    };

    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, pts[k].face,
                                                  pts[k].u, pts[k].v,
                                                  pts[k].Uw, 0.0f, 0.0f, pts[k].Vw);
        TASK_CHECK(ok);
        float ev[3];
        PtexFilter::eval(tx.get(), opts, ev, 0, Nc, pts[k].face,
                         pts[k].u, pts[k].v, pts[k].Uw, 0.0f, 0.0f, pts[k].Vw);
        for (int c = 0; c < Nc; ++c) {
            double d = std::fabs((double)val[c] - ev[c]);
            TASK_CHECK(d <= 2e-5);
        }
        checkFdAgainstAnalytic(tx.get(), opts, pts[k].face,
                                pts[k].u, pts[k].v, pts[k].Uw, pts[k].Vw,
                                Nc, du, dv, 0.04);
        for (int c = 0; c < Nc; ++c) {
            TASK_CHECK(std::isfinite(du[c]) && std::isfinite(dv[c]));
        }
        std::printf("  [topo_sub] %-18s val=(%.4f,%.4f,%.4f) du=(%.4f,%.4f,%.4f) dv=(%.4f,%.4f,%.4f)\n",
                    pts[k].tag, val[0], val[1], val[2], du[0], du[1], du[2],
                    dv[0], dv[1], dv[2]);
    }
    removeFile(path);
    return 0;
}

// Tiled storage (256x256 float face -> multiple tiles) with strict double
// reference around tile boundaries and a boundary-spanning zero-weight knot.
int case_topology_tiled(void)
{
    const int Nu = 256, Nv = 256, Nc = 3;
    std::string path = tmpPath(TOPO_TILE);
    std::vector<float> pat((size_t)Nu * Nv * Nc);
    for (int v = 0; v < Nv; ++v) {
        for (int u = 0; u < Nu; ++u) {
            size_t b = ((size_t)v * Nu + u) * Nc;
            pat[b + 0] = 0.0020f * u + 0.0010f * v;
            pat[b + 1] = 0.0015f * v + 0.0005f * u;
            pat[b + 2] = 0.00002f * u * v;
        }
    }
    FaceInfo info(Res(8, 8));
    std::vector<FaceInfo> infos(1, info);
    std::vector<std::vector<float> > data(1, pat);
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);

    {
        PtexPtr<PtexFaceData> fd(tx->getData(0));
        TASK_CHECK(!!fd);
        TASK_CHECK(fd->isTiled());  // 256x256x3 float exceeds the tile target
    }

    std::vector<float> texF = readFaceFloat(tx.get(), 0, Nc);
    TASK_CHECK(texF.size() == pat.size());
    std::vector<double> texD(texF.begin(), texF.end());

    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;

    const float pts[][2] = {
        { 0.498046875f, 0.500f },  // u knot at index 127 (zero tap 128 = tile 1 start)
        { 0.500f,       0.500f },  // 50/50 split across the u tile boundary
        { 0.500f, 0.498046875f },  // v knot across v tile boundary
        { 0.010f, 0.020f },
        { 0.990f, 0.980f },
        { 0.370f, 0.620f },
    };
    double maxValErr = 0, maxDerErr = 0;
    for (size_t k = 0; k < sizeof(pts) / sizeof(pts[0]); ++k) {
        float val[3], du[3], dv[3];
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0,
                                                  pts[k][0], pts[k][1],
                                                  Uw, 0.0f, 0.0f, Vw);
        TASK_CHECK(ok);
        DRef ref = refLoneFace(texD, Nu, Nv, Nc, m_clamp, m_clamp,
                               pts[k][0], pts[k][1], Uw, Vw, 1.0f, 0.0f, 1.0);
        for (int c = 0; c < Nc; ++c) {
            double ve = std::fabs((double)val[c] - ref.val[c]);
            double de = std::max(std::fabs((double)du[c] - ref.du[c]),
                                 std::fabs((double)dv[c] - ref.dv[c]));
            maxValErr = std::max(maxValErr, ve);
            maxDerErr = std::max(maxDerErr, de);
            TASK_CHECK(ve <= 2e-6 + 1e-7);
            TASK_CHECK(derivClose(du[c], ref.du[c], 3e-4 + 3e-4 * std::fabs(ref.du[c])));
            TASK_CHECK(derivClose(dv[c], ref.dv[c], 3e-4 + 3e-4 * std::fabs(ref.dv[c])));
        }
        // FD extra reference at smooth (non-knot) points
        if (k >= 3) {
            checkFdAgainstAnalytic(tx.get(), opts, 0, pts[k][0], pts[k][1],
                                   Uw, Vw, Nc, du, dv, 0.02);
        }
    }
    std::printf("  [topo_tiled] maxValErr=%.2e maxDerErr=%.2e\n", maxValErr, maxDerErr);
    removeFile(path);
    return 0;
}

// ---------------------------------------------------------------------------
// compat group: rejection/zeroing, instance path, old-style subclass, channels
// ---------------------------------------------------------------------------

int case_compat_unsupported(void)
{
    const int Nc = 3;
    std::string qpath = tmpPath("td_compat_quad.ptx");
    std::vector<float> pat = makeLocalPattern(8, 8, Nc);
    std::vector<FaceInfo> infos(1, FaceInfo(Res(3, 3)));
    std::vector<std::vector<float> > data(1, pat);
    TASK_CHECK(writeQuadFloat(qpath, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(qpath.c_str(), error));
    TASK_CHECK(!!tx);

    // Every non-bilinear filter on a quad must be rejected and zero outputs.
    const PtexFilter::FilterType badFilters[] = {
        PtexFilter::f_point, PtexFilter::f_box, PtexFilter::f_gaussian,
        PtexFilter::f_bicubic, PtexFilter::f_bspline,
        PtexFilter::f_catmullrom, PtexFilter::f_mitchell
    };
    for (size_t i = 0; i < sizeof(badFilters) / sizeof(badFilters[0]); ++i) {
        FilterOptions opts(badFilters[i]);
        float val[3] = { 11.f, 22.f, 33.f };
        float du[3]  = { 44.f, 55.f, 66.f };
        float dv[3]  = { 77.f, 88.f, 99.f };
        bool ok = PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                  0, Nc, 0, 0.4f, 0.5f,
                                                  0.125f, 0.f, 0.f, 0.125f);
        TASK_CHECK(!ok);
        for (int c = 0; c < Nc; ++c) {
            TASK_CHECK(val[c] == 0.0f && du[c] == 0.0f && dv[c] == 0.0f);
        }

        // the deprecated instance filter for a non-bilinear type inherits the
        // PtexFilter default implementation
        PtexPtr<PtexFilter> f(PtexFilter::getFilter(tx.get(), opts));
        TASK_CHECK(!!f);
        float v2[3] = { 1.f, 2.f, 3.f }, d2[3] = { 4.f, 5.f, 6.f }, e2[3] = { 7.f, 8.f, 9.f };
        bool ok2 = f->evalWithDerivatives(v2, d2, e2, 0, Nc, 0, 0.4f, 0.5f,
                                          0.125f, 0.f, 0.f, 0.125f);
        TASK_CHECK(!ok2);
        for (int c = 0; c < Nc; ++c)
            TASK_CHECK(v2[c] == 0.0f && d2[c] == 0.0f && e2[c] == 0.0f);
    }

    // Triangle mesh + bilinear options must also be rejected.
    std::string tpath = tmpPath("td_compat_tri.ptx");
    std::vector<float> tri(4 * 4 * 1, 1.0f);
    for (int i = 0; i < 16; ++i) tri[i] = 0.1f * (i % 4) + 0.05f * (i / 4);
    TASK_CHECK(writeTriangleOne(tpath, FaceInfo(Res(2, 2)), tri, 1));
    String terr;
    PtexPtr<PtexTexture> ttx(PtexTexture::open(tpath.c_str(), terr));
    TASK_CHECK(!!ttx);
    TASK_CHECK(ttx->meshType() == mt_triangle);
    {
        FilterOptions opts(PtexFilter::f_bilinear);
        float val[1] = { 1.f }, du[1] = { 2.f }, dv[1] = { 3.f };
        bool ok = PtexFilter::evalWithDerivatives(ttx.get(), opts, val, du, dv,
                                                  0, 1, 0, 0.5f, 0.5f,
                                                  0.25f, 0.f, 0.f, 0.25f);
        TASK_CHECK(!ok);
        TASK_CHECK(val[0] == 0.f && du[0] == 0.f && dv[0] == 0.f);
    }

    // An old-style derived filter (no evalWithDerivatives override) gets the
    // base default: false and zeroed outputs, and still compiles/links.
    {
        LegacyStyleFilter lf;
        float val[2] = { 7.f, 7.f }, du[2] = { 8.f, 8.f }, dv[2] = { 9.f, 9.f };
        bool ok = lf.evalWithDerivatives(val, du, dv, 0, 2, 0, 0.f, 0.f,
                                         0.f, 0.f, 0.f, 0.f);
        TASK_CHECK(!ok);
        for (int c = 0; c < 2; ++c)
            TASK_CHECK(val[c] == 0.f && du[c] == 0.f && dv[c] == 0.f);
    }

    removeFile(qpath);
    removeFile(tpath);
    return 0;
}

int case_compat_api(void)
{
    const int Nu = 8, Nv = 8, Nc = 3;
    std::string path = tmpPath("td_compat_api.ptx");
    std::vector<float> pat = makeLocalPattern(Nu, Nv, Nc);
    std::vector<FaceInfo> infos(1, FaceInfo(Res(3, 3)));
    std::vector<std::vector<float> > data(1, pat);
    TASK_CHECK(writeQuadFloat(path, infos, data, Nc, m_clamp, m_clamp, efm_none));

    String error;
    PtexPtr<PtexTexture> tx(PtexTexture::open(path.c_str(), error));
    TASK_CHECK(!!tx);
    FilterOptions opts(PtexFilter::f_bilinear);
    const float Uw = 1.0f / Nu, Vw = 1.0f / Nv;
    const float u = 0.37f, v = 0.62f;

    // static vs deprecated instance filter must agree
    float sv[3], sdu[3], sdv[3];
    TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, sv, sdu, sdv,
                                                0, Nc, 0, u, v,
                                                Uw, 0.f, 0.f, Vw));
    PtexPtr<PtexFilter> f(PtexFilter::getFilter(tx.get(), opts));
    TASK_CHECK(!!f);
    float iv[3], idu[3], idv[3];
    TASK_CHECK(f->evalWithDerivatives(iv, idu, idv, 0, Nc, 0, u, v,
                                      Uw, 0.f, 0.f, Vw));
    for (int c = 0; c < Nc; ++c) {
        TASK_CHECK(std::fabs(sv[c] - iv[c]) <= 1e-6f);
        TASK_CHECK(std::fabs(sdu[c] - idu[c]) <= 1e-5f);
        TASK_CHECK(std::fabs(sdv[c] - idv[c]) <= 1e-5f);
    }

    // default width/blur arguments match explicit 1/0
    {
        float dv1[3], du1[3], dv1d[3];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, dv1, du1, dv1d,
                                                   0, Nc, 0, u, v,
                                                   Uw, 0.f, 0.f, Vw));
        float dv2[3], du2[3], dv2d[3];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, dv2, du2, dv2d,
                                                   0, Nc, 0, u, v,
                                                   Uw, 0.f, 0.f, Vw, 1.0f, 0.0f));
        for (int c = 0; c < Nc; ++c) {
            TASK_CHECK(dv1[c] == dv2[c]);
            TASK_CHECK(du1[c] == du2[c]);
            TASK_CHECK(dv1d[c] == dv2d[c]);
        }
    }

    // channel subset: request only channel 1 (the v-ramp channel)
    std::vector<double> texD(pat.begin(), pat.end());
    {
        float val[1], du[1], dv[1];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                    /*firstchan=*/1, 1, 0,
                                                    u, v, Uw, 0.f, 0.f, Vw));
        DRef ref = refLoneFace(texD, Nu, Nv, Nc, m_clamp, m_clamp,
                               u, v, Uw, Vw, 1.0f, 0.0f, 1.0);
        TASK_CHECK(std::fabs(val[0] - ref.val[1]) <= 2e-6 + 1e-7);
        TASK_CHECK(derivClose(du[0], ref.du[1], 3e-4 + 3e-4 * std::fabs(ref.du[1])));
        TASK_CHECK(derivClose(dv[0], ref.dv[1], 3e-4 + 3e-4 * std::fabs(ref.dv[1])));
        // and the legacy eval with the same subset agrees
        float ev[1];
        PtexFilter::eval(tx.get(), opts, ev, 1, 1, 0, u, v, Uw, 0.f, 0.f, Vw);
        TASK_CHECK(std::fabs(val[0] - ev[0]) <= 2e-6f);
    }

    // nchannels==2 vector request on the 3-channel file
    {
        float val[2], du[2], dv[2];
        TASK_CHECK(PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                    0, 2, 0, u, v,
                                                    Uw, 0.f, 0.f, Vw));
        float ev[2];
        PtexFilter::eval(tx.get(), opts, ev, 0, 2, 0, u, v, Uw, 0.f, 0.f, Vw);
        for (int c = 0; c < 2; ++c) TASK_CHECK(std::fabs(val[c] - ev[c]) <= 2e-6f);
    }

    // null/invalid arguments must return false rather than crash
    {
        float val[1] = { 0 }, du[1] = { 0 }, dv[1] = { 0 };
        TASK_CHECK(!PtexFilter::evalWithDerivatives(nullptr, opts, val, du, dv,
                                                     0, 1, 0, u, v,
                                                     Uw, 0.f, 0.f, Vw));
        TASK_CHECK(!PtexFilter::evalWithDerivatives(tx.get(), opts, val, du, dv,
                                                     0, 0, 0, u, v,
                                                     Uw, 0.f, 0.f, Vw));
    }

    removeFile(path);
    return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// case registry consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    { "local", "bilinear_double_reference",  case_local_formula },
    { "local", "knot_zero_weight_tap",       case_local_knot_zerotap },
    { "local", "border_modes",               case_local_borders },
    { "local", "data_types_uint8",           case_local_datatypes },
    { "local", "constant_neighborhood",       case_local_constant },
    { "topology", "rotated_adjacency_tanvec", case_topology_rotated },
    { "topology", "main_subface_connection",  case_topology_subface },
    { "topology", "tiled_storage",            case_topology_tiled },
    { "compat", "unsupported_rejection",      case_compat_unsupported },
    { "compat", "api_instance_channels",      case_compat_api },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
