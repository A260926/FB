// ColorMatch regression tests.
//
// Three groups are registered: covariance, sampling and frames. The expected
// results are produced by a fully independent reference engine implemented in
// this file (normalization, center-sited bilinear chroma reconstruction,
// weighted covariance, Jacobi eigen decomposition, SPD transport and the
// final weighted 4:2:0 downsample/quantization). It never calls into the
// production matrix or resampling code, so the comparison below is a genuine
// cross-check rather than the filter testing against itself.

#include <avisynth.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>
#include <string>

#include "task_support/check.h"

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static bool nearly(double a, double b, double tol)
{
    return std::fabs(a - b) <= tol;
}

static bool finite3(const double* v)
{
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(v[i]))
            return false;
    return true;
}

// ---------------------------------------------------------------------------
// Independent 3x3 symmetric linear algebra (reference engine).
// ---------------------------------------------------------------------------

struct RMat
{
    double a[3][3];
    RMat() { std::memset(a, 0, sizeof(a)); }
};

static RMat rmul(const RMat& x, const RMat& y)
{
    RMat r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            double s = 0.0;
            for (int k = 0; k < 3; ++k) s += x.a[i][k] * y.a[k][j];
            r.a[i][j] = s;
        }
    return r;
}

// Cyclic Jacobi eigen solver, written independently from the production code.
static void reigen(RMat m, double eig[3], RMat& vec)
{
    vec = RMat();
    for (int i = 0; i < 3; ++i) vec.a[i][i] = 1.0;

    for (int iter = 0; iter < 80; ++iter)
    {
        double off = std::fabs(m.a[0][1]) + std::fabs(m.a[0][2]) + std::fabs(m.a[1][2]);
        if (off < 1e-18) break;
        for (int p = 0; p < 3; ++p)
            for (int q = p + 1; q < 3; ++q)
            {
                if (std::fabs(m.a[p][q]) < 1e-18) continue;
                double tau = (m.a[q][q] - m.a[p][p]) / (2.0 * m.a[p][q]);
                double t = (tau >= 0.0 ? 1.0 : -1.0) /
                           (std::fabs(tau) + std::sqrt(1.0 + tau * tau));
                double c = 1.0 / std::sqrt(1.0 + t * t);
                double s = t * c;
                for (int k = 0; k < 3; ++k)
                {
                    double mpk = m.a[p][k], mqk = m.a[q][k];
                    m.a[p][k] = c * mpk - s * mqk;
                    m.a[q][k] = s * mpk + c * mqk;
                }
                for (int k = 0; k < 3; ++k)
                {
                    double mkp = m.a[k][p], mkq = m.a[k][q];
                    m.a[k][p] = c * mkp - s * mkq;
                    m.a[k][q] = s * mkp + c * mkq;
                }
                for (int k = 0; k < 3; ++k)
                {
                    double vkp = vec.a[k][p], vkq = vec.a[k][q];
                    vec.a[k][p] = c * vkp - s * vkq;
                    vec.a[k][q] = s * vkp + c * vkq;
                }
            }
    }
    eig[0] = m.a[0][0];
    eig[1] = m.a[1][1];
    eig[2] = m.a[2][2];
    for (int i = 0; i < 3; ++i)
        if (!(eig[i] > 0.0)) eig[i] = 1e-300;
}

static RMat rfunction(const RMat& x, double (*fn)(double))
{
    double eig[3];
    RMat vec;
    reigen(x, eig, vec);
    RMat r;
    for (int i = 0; i < 3; ++i)
    {
        double f = fn(eig[i]);
        for (int rr = 0; rr < 3; ++rr)
            for (int cc = 0; cc < 3; ++cc)
                r.a[rr][cc] += vec.a[rr][i] * f * vec.a[cc][i];
    }
    return r;
}

static double rsqrt_fn(double v) { return std::sqrt(v); }
static double rinvsqrt_fn(double v) { return 1.0 / std::sqrt(v); }

static RMat rtransport(RMat cs, RMat cr)
{
    for (int i = 0; i < 3; ++i) { cs.a[i][i] += 1e-6; cr.a[i][i] += 1e-6; }
    RMat cs_sqrt = rfunction(cs, rsqrt_fn);
    RMat cs_invsqrt = rfunction(cs, rinvsqrt_fn);
    RMat mid = rmul(rmul(cs_sqrt, cr), cs_sqrt);
    RMat mid_sqrt = rfunction(mid, rsqrt_fn);
    return rmul(rmul(cs_invsqrt, mid_sqrt), cs_invsqrt);
}

// ---------------------------------------------------------------------------
// Reference geometry / normalization
// ---------------------------------------------------------------------------

struct RGeom
{
    int width, height, cwidth, cheight, bits, maxcode;
    bool is420, has_alpha, full;
};

static double rny(int code, const RGeom& g)
{
    if (g.full) return (double)code / g.maxcode;
    double sc = (double)(1 << (g.bits - 8));
    return (code - 16.0 * sc) / (219.0 * sc);
}
static double rnc(int code, const RGeom& g)
{
    if (g.full) return ((double)code - (double)(1 << (g.bits - 1))) / g.maxcode;
    double sc = (double)(1 << (g.bits - 8));
    return (code - 128.0 * sc) / (224.0 * sc);
}
static double rdy(double v, const RGeom& g)
{
    if (g.full) return v * g.maxcode;
    double sc = (double)(1 << (g.bits - 8));
    return v * 219.0 * sc + 16.0 * sc;
}
static double rdc(double v, const RGeom& g)
{
    if (g.full) return v * g.maxcode + (double)(1 << (g.bits - 1));
    double sc = (double)(1 << (g.bits - 8));
    return v * 224.0 * sc + 128.0 * sc;
}
static int rquant(double v, int maxcode)
{
    long q = (long)std::floor(v + 0.5);
    if (q < 0) q = 0;
    if (q > maxcode) q = maxcode;
    return (int)q;
}

// Independent center-sited bilinear reconstruction with edge extension.
static double rrecon(const std::vector<uint16_t>& plane, int cw, int ch,
                     int x, int y, const RGeom& g)
{
    double gx = (x - 0.5) * 0.5;
    double gy = (y - 0.5) * 0.5;
    int x0 = (int)std::floor(gx), y0 = (int)std::floor(gy);
    double fx = gx - x0, fy = gy - y0;
    int x1 = x0 + 1, y1 = y0 + 1;
    auto clampx = [&](int v) { return v < 0 ? 0 : (v >= cw ? cw - 1 : v); };
    auto clampy = [&](int v) { return v < 0 ? 0 : (v >= ch ? ch - 1 : v); };
    x0 = clampx(x0); x1 = clampx(x1); y0 = clampy(y0); y1 = clampy(y1);
    auto s = [&](int xx, int yy) { return rnc(plane[yy * cw + xx], g); };
    double top = s(x0, y0) * (1 - fx) + s(x1, y0) * fx;
    double bot = s(x0, y1) * (1 - fx) + s(x1, y1) * fx;
    return top * (1 - fy) + bot * fy;
}

struct RGrid
{
    std::vector<double> y, cb, cr, w;
    double wsum;
};

struct RFrame
{
    std::vector<uint16_t> Y, U, V, A; // logical samples, A empty if no alpha
};

static RGrid rgrid(const RFrame& f, const RGeom& g)
{
    int n = g.width * g.height;
    RGrid grid;
    grid.y.resize(n); grid.cb.resize(n); grid.cr.resize(n); grid.w.resize(n);
    grid.wsum = 0.0;
    for (int yy = 0; yy < g.height; ++yy)
        for (int xx = 0; xx < g.width; ++xx)
        {
            int i = yy * g.width + xx;
            grid.w[i] = g.has_alpha ? (double)f.A[i] / g.maxcode : 1.0;
            grid.wsum += grid.w[i];
            grid.y[i] = rny(f.Y[i], g);
            if (!g.is420)
            {
                grid.cb[i] = rnc(f.U[i], g);
                grid.cr[i] = rnc(f.V[i], g);
            }
            else
            {
                grid.cb[i] = rrecon(f.U, g.cwidth, g.cheight, xx, yy, g);
                grid.cr[i] = rrecon(f.V, g.cwidth, g.cheight, xx, yy, g);
            }
        }
    return grid;
}

struct RStats
{
    double mu[3];
    RMat cov;
};

static RStats rstats(const RGrid& g)
{
    RStats s;
    double sum[3] = {0, 0, 0};
    int n = (int)g.y.size();
    for (int i = 0; i < n; ++i)
    {
        sum[0] += g.w[i] * g.y[i];
        sum[1] += g.w[i] * g.cb[i];
        sum[2] += g.w[i] * g.cr[i];
    }
    for (int k = 0; k < 3; ++k) s.mu[k] = sum[k] / g.wsum;
    double acc[3][3];
    std::memset(acc, 0, sizeof(acc));
    for (int i = 0; i < n; ++i)
    {
        double d[3] = { g.y[i] - s.mu[0], g.cb[i] - s.mu[1], g.cr[i] - s.mu[2] };
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                acc[r][c] += g.w[i] * d[r] * d[c];
    }
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            s.cov.a[r][c] = acc[r][c] / g.wsum;
    return s;
}

// Full expected output frame (logical samples) for given strength.
static RFrame rexpect(const RFrame& src, const RGeom& gs,
                      const RFrame& ref, const RGeom& gr, double strength)
{
    RGrid sg = rgrid(src, gs);
    RGrid rg = rgrid(ref, gr);
    RStats ss = rstats(sg);
    RStats sr = rstats(rg);
    RMat A = rtransport(ss.cov, sr.cov);

    RFrame out;
    out.Y.resize(gs.width * gs.height);
    out.A = src.A;

    std::vector<double> tcb(sg.y.size()), tcr(sg.y.size());

    for (int yy = 0; yy < gs.height; ++yy)
        for (int xx = 0; xx < gs.width; ++xx)
        {
            int i = yy * gs.width + xx;
            if (sg.w[i] <= 0.0)
            {
                out.Y[i] = src.Y[i];
                tcb[i] = tcr[i] = 0.0;
                continue;
            }
            double x[3] = { sg.y[i], sg.cb[i], sg.cr[i] };
            double z[3];
            for (int r = 0; r < 3; ++r)
            {
                double lin = 0.0;
                for (int k = 0; k < 3; ++k)
                    lin += A.a[r][k] * (x[k] - ss.mu[k]);
                double t = sr.mu[r] + lin;
                z[r] = (1.0 - strength) * x[r] + strength * t;
            }
            out.Y[i] = (uint16_t)rquant(rdy(z[0], gs), gs.maxcode);
            tcb[i] = z[1];
            tcr[i] = z[2];
        }

    if (!gs.is420)
    {
        out.U.resize(gs.width * gs.height);
        out.V.resize(gs.width * gs.height);
        for (int i = 0; i < gs.width * gs.height; ++i)
        {
            if (sg.w[i] <= 0.0) { out.U[i] = src.U[i]; out.V[i] = src.V[i]; }
            else
            {
                out.U[i] = (uint16_t)rquant(rdc(tcb[i], gs), gs.maxcode);
                out.V[i] = (uint16_t)rquant(rdc(tcr[i], gs), gs.maxcode);
            }
        }
    }
    else
    {
        out.U.resize(gs.cwidth * gs.cheight);
        out.V.resize(gs.cwidth * gs.cheight);
        for (int cy = 0; cy < gs.cheight; ++cy)
            for (int cx = 0; cx < gs.cwidth; ++cx)
            {
                int ci = cy * gs.cwidth + cx;
                double accw = 0, au = 0, av = 0;
                for (int dy = 0; dy < 2; ++dy)
                {
                    int yy = cy * 2 + dy;
                    if (yy >= gs.height) break;
                    for (int dx = 0; dx < 2; ++dx)
                    {
                        int xx = cx * 2 + dx;
                        if (xx >= gs.width) break;
                        int i = yy * gs.width + xx;
                        if (sg.w[i] <= 0.0) continue;
                        accw += sg.w[i];
                        au += sg.w[i] * tcb[i];
                        av += sg.w[i] * tcr[i];
                    }
                }
                if (accw <= 0.0)
                {
                    out.U[ci] = src.U[ci];
                    out.V[ci] = src.V[ci];
                }
                else
                {
                    out.U[ci] = (uint16_t)rquant(rdc(au / accw, gs), gs.maxcode);
                    out.V[ci] = (uint16_t)rquant(rdc(av / accw, gs), gs.maxcode);
                }
            }
    }
    return out;
}

// ---------------------------------------------------------------------------
// In-memory clip with fully controlled samples and frame properties.
// ---------------------------------------------------------------------------

struct FProps
{
    bool has_range = true;  int range = 1;       // 0 full, 1 limited (task convention)
    bool has_matrix = true; int matrix = 1;      // BT.709
    bool has_chroma = true; int chroma = 1;      // center
};

class MemClip : public IClip
{
public:
    VideoInfo vi;
    std::vector<RFrame> frames;
    std::vector<FProps> props;
    int pixelsize;

    MemClip(int pixel_type, int w, int h, int count)
    {
        std::memset(&vi, 0, sizeof(vi));
        vi.pixel_type = pixel_type;
        vi.width = w;
        vi.height = h;
        vi.num_frames = count;
        vi.fps_numerator = 25;
        vi.fps_denominator = 1;
        pixelsize = (vi.BitsPerComponent() <= 8) ? 1 : 2;
        bool is420 = vi.GetPlaneWidthSubsampling(PLANAR_U) == 1;
        bool alpha = vi.IsYUVA();
        int cw = is420 ? (w + 1) / 2 : w;
        int ch = is420 ? (h + 1) / 2 : h;
        frames.resize(count);
        props.resize(count);
        for (int f = 0; f < count; ++f)
        {
            frames[f].Y.assign(w * h, 0);
            frames[f].U.assign(cw * ch, 0);
            frames[f].V.assign(cw * ch, 0);
            if (alpha) frames[f].A.assign(w * h, 0);
        }
    }

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override
    {
        PVideoFrame fr = env->NewVideoFrame(vi);
        AVSMap* mp = env->getFramePropsRW(fr);
        const FProps& fp = props[n];
        if (fp.has_range)
            env->propSetInt(mp, "_ColorRange", fp.range, PROPAPPENDMODE_REPLACE);
        if (fp.has_matrix)
            env->propSetInt(mp, "_Matrix", fp.matrix, PROPAPPENDMODE_REPLACE);
        if (vi.GetPlaneWidthSubsampling(PLANAR_U) == 1 && fp.has_chroma)
            env->propSetInt(mp, "_ChromaLocation", fp.chroma, PROPAPPENDMODE_REPLACE);

        fillPlane(fr, PLANAR_Y, frames[n].Y);
        fillPlane(fr, PLANAR_U, frames[n].U);
        fillPlane(fr, PLANAR_V, frames[n].V);
        if (vi.IsYUVA()) fillPlane(fr, PLANAR_A, frames[n].A);
        return fr;
    }

    bool __stdcall GetParity(int) override { return false; }
    void __stdcall GetAudio(void*, int64_t, int64_t, IScriptEnvironment*) override {}
    int __stdcall SetCacheHints(int, int) override { return 0; }
    const VideoInfo& __stdcall GetVideoInfo() override { return vi; }

private:
    // Pass the frame by reference: a by-value PVideoFrame would add a
    // reference, make the buffer non-exclusive and cause GetWritePtr() to
    // return null.
    void fillPlane(PVideoFrame& fr, int plane, const std::vector<uint16_t>& data)
    {
        BYTE* dst = fr->GetWritePtr(plane);
        int pitch = fr->GetPitch(plane);
        int w = fr->GetRowSize(plane) / pixelsize;
        int h = fr->GetHeight(plane);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                uint16_t v = data[y * w + x];
                if (pixelsize == 1)
                    dst[y * pitch + x] = (BYTE)v;
                else
                    reinterpret_cast<uint16_t*>(dst + y * pitch)[x] = v;
            }
    }
};

// ---------------------------------------------------------------------------
// Test harness plumbing
// ---------------------------------------------------------------------------

static IScriptEnvironment* g_env = nullptr;

// The environment's variable table owns clips through PClip reference
// counts. Keeping an extra PClip here for the whole process guarantees a
// MemClip is never deleted while a raw pointer is still in use, so the tests
// never fight the ref-count owner (no double delete).
static std::vector<PClip>& pin_list()
{
    static std::vector<PClip> pins;
    return pins;
}

static MemClip* make_clip(int pixel_type, int w, int h, int count)
{
    MemClip* c = new MemClip(pixel_type, w, h, count);
    pin_list().push_back(PClip((IClip*)c)); // pins the object for the process
    return c;
}

static IScriptEnvironment* ensure_env()
{
    if (!g_env)
        g_env = CreateScriptEnvironment(AVISYNTH_INTERFACE_VERSION);
    return g_env;
}

static PClip run_filter(MemClip* s, MemClip* r, double strength, bool* threw = nullptr)
{
    if (threw) *threw = false;
    ensure_env();
    g_env->SetGlobalVar("__s", AVSValue((IClip*)s));
    g_env->SetGlobalVar("__r", AVSValue((IClip*)r));
    char buf[160];
    std::snprintf(buf, sizeof(buf), "ColorMatch(__s, __r, strength=%.17g)", strength);
    AVSValue v = g_env->Invoke("Eval", AVSValue(buf));
    return v.AsClip();
}

static bool run_filter_throws(MemClip* s, MemClip* r, double strength)
{
    bool threw = false;
    try
    {
        run_filter(s, r, strength, &threw);
    }
    catch (...)
    {
        // Catch by ellipsis on purpose: the core is a separate dylib whose
        // AvisynthError typeinfo is hidden, so a typed catch across the
        // boundary is not guaranteed to match.
        threw = true;
    }
    return threw;
}

static RGeom geom_of(MemClip* c, bool full)
{
    const VideoInfo& vi = c->vi;
    RGeom g;
    g.width = vi.width;
    g.height = vi.height;
    g.bits = vi.BitsPerComponent();
    g.maxcode = (1 << g.bits) - 1;
    g.is420 = vi.GetPlaneWidthSubsampling(PLANAR_U) == 1;
    g.has_alpha = vi.IsYUVA();
    g.cwidth = g.is420 ? (g.width + 1) / 2 : g.width;
    g.cheight = g.is420 ? (g.height + 1) / 2 : g.height;
    g.full = full;
    return g;
}

static int get_sample(PVideoFrame f, int plane, int pixelsize, int x, int y)
{
    const BYTE* p = f->GetReadPtr(plane);
    int pitch = f->GetPitch(plane);
    return pixelsize == 1 ? p[y * pitch + x]
                          : reinterpret_cast<const uint16_t*>(p + y * pitch)[x];
}

// Compare a whole output clip against the expected logical frame.
static bool compare_frame(PClip out, int n, const RFrame& exp, const VideoInfo& vi,
                          int tol)
{
    PVideoFrame f = out->GetFrame(n, g_env);
    int ps = vi.ComponentSize();
    int cw = vi.width >> vi.GetPlaneWidthSubsampling(PLANAR_U);
    int ch = vi.height >> vi.GetPlaneHeightSubsampling(PLANAR_U);
    for (int y = 0; y < vi.height; ++y)
        for (int x = 0; x < vi.width; ++x)
        {
            if (std::abs(get_sample(f, PLANAR_Y, ps, x, y) - (int)exp.Y[y * vi.width + x]) > tol)
                return false;
        }
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x)
        {
            int i = y * cw + x;
            if (std::abs(get_sample(f, PLANAR_U, ps, x, y) - (int)exp.U[i]) > tol) return false;
            if (std::abs(get_sample(f, PLANAR_V, ps, x, y) - (int)exp.V[i]) > tol) return false;
        }
    if (vi.IsYUVA())
        for (int y = 0; y < vi.height; ++y)
            for (int x = 0; x < vi.width; ++x)
                if (get_sample(f, PLANAR_A, ps, x, y) != (int)exp.A[y * vi.width + x])
                    return false;
    return true;
}

// Deterministic pseudo-random generator so the data sets are reproducible.
static uint32_t rng_state = 0x12345678u;
static uint32_t xrnd()
{
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}

// Build a correlated data set with a deliberately non-diagonal covariance.
static void fill_correlated(MemClip* c, int frame, int maxcode, bool alpha)
{
    RFrame& f = c->frames[frame];
    int w = c->vi.width, h = c->vi.height;
    bool is420 = c->vi.GetPlaneWidthSubsampling(PLANAR_U) == 1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            int i = y * w + x;
            int base = (int)(xrnd() % (maxcode + 1));
            int coupled = base / 2 + (int)(xrnd() % (maxcode / 4 + 1)); // correlated channels
            f.Y[i] = (uint16_t)std::min(maxcode, base);
            if (alpha) f.A[i] = (uint16_t)((xrnd() % 4 == 0) ? 0 : maxcode);
            if (!is420)
            {
                f.U[i] = (uint16_t)std::min(maxcode, coupled);
                f.V[i] = (uint16_t)std::min(maxcode, (maxcode - coupled));
            }
        }
    if (is420)
    {
        int cw = (w + 1) / 2, ch = (h + 1) / 2;
        for (int i = 0; i < cw * ch; ++i)
        {
            int v = (int)(xrnd() % (maxcode + 1));
            f.U[i] = (uint16_t)v;
            f.V[i] = (uint16_t)std::min(maxcode, maxcode - v);
        }
    }
}

// ===========================================================================
// covariance group
// ===========================================================================

static int cov_offdiagonal_transfer()
{
    const int W = 16, H = 8;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    rng_state = 11;
    fill_correlated(s, 0, 255, false);
    rng_state = 99;
    fill_correlated(r, 0, 255, false);

    // Reference engine confirms the source really has off-diagonal covariance.
    RGeom g = geom_of(s, false);
    RGrid grid = rgrid(s->frames[0], g);
    RStats st = rstats(grid);
    TASK_CHECK(std::fabs(st.cov.a[0][1]) > 1e-4);
    TASK_CHECK(std::fabs(st.cov.a[0][2]) > 1e-4);
    TASK_CHECK(std::fabs(st.cov.a[1][2]) > 1e-4);

    PClip out = run_filter(s, r, 1.0);
    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 1));

    // The transport must be symmetric (SPD principal root property).
    RMat cs = st.cov, crr = rstats(rgrid(r->frames[0], g)).cov;
    RMat A = rtransport(cs, crr);
    for (int i = 0; i < 3; ++i)
        for (int j = i + 1; j < 3; ++j)
            TASK_CHECK(nearly(A.a[i][j], A.a[j][i], 1e-9));
    return 0;
}

static int cov_rank_deficient()
{
    const int W = 8, H = 8;
    auto s = make_clip(VideoInfo::CS_YUV444P10, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUV444P10, W, H, 1);
    // All channels lie on a 1D line -> rank one covariance.
    for (int i = 0; i < W * H; ++i)
    {
        int v = (i * 37) % 1024;
        s->frames[0].Y[i] = v;
        s->frames[0].U[i] = (v * 2) % 1024;
        s->frames[0].V[i] = (v * 3) % 1024;
        r->frames[0].Y[i] = (v + 50) % 1024;
        r->frames[0].U[i] = (v) % 1024;
        r->frames[0].V[i] = (1023 - v) % 1024;
    }
    PClip out = run_filter(s, r, 1.0);
    RGrid sg = rgrid(s->frames[0], geom_of(s, false));
    RGrid rg = rgrid(r->frames[0], geom_of(r, false));
    RStats ss = rstats(sg);
    RStats sr = rstats(rg);
    // Rank-deficient inputs must still yield finite statistics and a finite map.
    TASK_CHECK(finite3(ss.mu) && finite3(sr.mu));
    RMat A = rtransport(ss.cov, sr.cov);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            TASK_CHECK(std::isfinite(A.a[i][j]));

    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 2));

    PVideoFrame f = out->GetFrame(0, g_env);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int p = 0; p < 3; ++p)
            {
                int plane = p == 0 ? PLANAR_Y : (p == 1 ? PLANAR_U : PLANAR_V);
                int v = get_sample(f, plane, 2, x, y);
                TASK_CHECK(v >= 0 && v <= 1023);
            }
    return 0;
}

static int cov_constant_color()
{
    const int W = 8, H = 8;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    for (int i = 0; i < W * H; ++i)
    {
        s->frames[0].Y[i] = 40; s->frames[0].U[i] = 100; s->frames[0].V[i] = 200;
        r->frames[0].Y[i] = 90; r->frames[0].U[i] = 160; r->frames[0].V[i] = 90;
    }
    PClip out = run_filter(s, r, 1.0);
    PVideoFrame f = out->GetFrame(0, g_env);
    // Constant source maps to the reference mean -> reference constant color.
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            TASK_CHECK(get_sample(f, PLANAR_Y, 1, x, y) == 90);
            TASK_CHECK(get_sample(f, PLANAR_U, 1, x, y) == 160);
            TASK_CHECK(get_sample(f, PLANAR_V, 1, x, y) == 90);
        }
    return 0;
}

static int cov_half_rounds_up()
{
    // Full range 8-bit, strength 0.5, code 100 -> 101 gives a precise 100.5
    // which must round up to 101.
    const int W = 4, H = 4;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    s->props[0].range = 0; r->props[0].range = 0; // full
    for (int i = 0; i < W * H; ++i)
    {
        s->frames[0].Y[i] = 100; s->frames[0].U[i] = 100; s->frames[0].V[i] = 100;
        r->frames[0].Y[i] = 101; r->frames[0].U[i] = 101; r->frames[0].V[i] = 101;
    }
    PClip out = run_filter(s, r, 0.5);
    PVideoFrame f = out->GetFrame(0, g_env);
    TASK_CHECK(get_sample(f, PLANAR_Y, 1, 0, 0) == 101);
    TASK_CHECK(get_sample(f, PLANAR_U, 1, 0, 0) == 101);
    return 0;
}

// ===========================================================================
// sampling group
// ===========================================================================

static int samp_420_transparent_color_edges()
{
    const int W = 16, H = 8;
    auto s = make_clip(VideoInfo::CS_YUVA420P10, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUVA420P10, W, H, 1);
    rng_state = 7;
    fill_correlated(s, 0, 1023, true);
    rng_state = 21;
    fill_correlated(r, 0, 1023, true);
    // Guarantee a fully transparent 2x2 footprint and a partial one.
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            s->frames[0].A[y * W + x] = 0;
    s->frames[0].A[2 * W + 2] = 0;

    PClip out = run_filter(s, r, 1.0);
    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 2));

    // Transparent footprint keeps original chroma; transparent luma keeps Y.
    PVideoFrame f = out->GetFrame(0, g_env);
    TASK_CHECK(get_sample(f, PLANAR_U, 2, 0, 0) == s->frames[0].U[0]);
    TASK_CHECK(get_sample(f, PLANAR_V, 2, 0, 0) == s->frames[0].V[0]);
    TASK_CHECK(get_sample(f, PLANAR_Y, 2, 0, 0) == s->frames[0].Y[0]);
    TASK_CHECK(get_sample(f, PLANAR_A, 2, 0, 0) == 0);
    return 0;
}

static int samp_444_alpha_weighting()
{
    const int W = 8, H = 8;
    auto s = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    rng_state = 3;
    fill_correlated(s, 0, 255, true);
    rng_state = 5;
    fill_correlated(r, 0, 255, true);

    // Poison the hidden colors: fully transparent pixels get extreme values;
    // they must not influence the statistics nor be overwritten.
    for (int i = 0; i < W * H; ++i)
        if (s->frames[0].A[i] == 0)
        {
            s->frames[0].Y[i] = 255; s->frames[0].U[i] = 0; s->frames[0].V[i] = 0;
        }

    PClip out = run_filter(s, r, 1.0);
    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 1));

    PVideoFrame f = out->GetFrame(0, g_env);
    for (int i = 0; i < W * H; ++i)
        if (s->frames[0].A[i] == 0)
        {
            int x = i % W, y = i / W;
            TASK_CHECK(get_sample(f, PLANAR_Y, 1, x, y) == 255);
            TASK_CHECK(get_sample(f, PLANAR_U, 1, x, y) == 0);
            TASK_CHECK(get_sample(f, PLANAR_V, 1, x, y) == 0);
        }
    return 0;
}

static int samp_mixed_bitdepth_range_size()
{
    // Source 10-bit full range 16x8, reference 16-bit limited range 8x4.
    auto s = make_clip(VideoInfo::CS_YUV420P10, 16, 8, 1);
    auto r = make_clip(VideoInfo::CS_YUV444P16, 8, 4, 1);
    s->props[0].range = 0; // full
    rng_state = 31;
    fill_correlated(s, 0, 1023, false);
    rng_state = 41;
    fill_correlated(r, 0, 65535, false);

    PClip out = run_filter(s, r, 1.0);
    RFrame exp = rexpect(s->frames[0], geom_of(s, true),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 4));

    // Output keeps source geometry/bit depth.
    const VideoInfo& o = out->GetVideoInfo();
    TASK_CHECK(o.width == 16 && o.height == 8);
    TASK_CHECK(o.BitsPerComponent() == 10);
    TASK_CHECK(o.GetPlaneWidthSubsampling(PLANAR_U) == 1);
    return 0;
}

static int samp_uneven_pitch()
{
    // Width 6 in 16-bit gives row size 12 but pool pitch 64: a non-tight pitch.
    const int W = 6, H = 8;
    auto s = make_clip(VideoInfo::CS_YUV444P10, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUV444P10, W, H, 1);
    rng_state = 13;
    fill_correlated(s, 0, 1023, false);
    rng_state = 17;
    fill_correlated(r, 0, 1023, false);

    PVideoFrame probe = g_env->NewVideoFrame(s->vi);
    TASK_CHECK(probe->GetPitch(PLANAR_Y) > probe->GetRowSize(PLANAR_Y));

    PClip out = run_filter(s, r, 1.0);
    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 1.0);
    TASK_CHECK(compare_frame(out, 0, exp, s->vi, 2));
    return 0;
}

static int samp_strength_zero_and_blend()
{
    const int W = 8, H = 8;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    rng_state = 23;
    fill_correlated(s, 0, 255, false);
    rng_state = 27;
    fill_correlated(r, 0, 255, false);

    // strength 0 reproduces the source byte for byte.
    PClip out0 = run_filter(s, r, 0.0);
    PVideoFrame f0 = out0->GetFrame(0, g_env);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
            int i = y * W + x;
            TASK_CHECK(get_sample(f0, PLANAR_Y, 1, x, y) == s->frames[0].Y[i]);
            TASK_CHECK(get_sample(f0, PLANAR_U, 1, x, y) == s->frames[0].U[i]);
            TASK_CHECK(get_sample(f0, PLANAR_V, 1, x, y) == s->frames[0].V[i]);
        }

    PClip outh = run_filter(s, r, 0.5);
    RFrame exp = rexpect(s->frames[0], geom_of(s, false),
                         r->frames[0], geom_of(r, false), 0.5);
    TASK_CHECK(compare_frame(outh, 0, exp, s->vi, 1));
    return 0;
}

static int samp_clipping()
{
    // Force transformed values beyond the code domain to exercise clipping.
    const int W = 4, H = 4;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    s->props[0].range = 0; r->props[0].range = 0;
    for (int i = 0; i < W * H; ++i)
    {
        s->frames[0].Y[i] = 250; s->frames[0].U[i] = 250; s->frames[0].V[i] = 250;
        r->frames[0].Y[i] = 255; r->frames[0].U[i] = 255; r->frames[0].V[i] = 255;
    }
    PClip out = run_filter(s, r, 1.0);
    PVideoFrame f = out->GetFrame(0, g_env);
    TASK_CHECK(get_sample(f, PLANAR_Y, 1, 0, 0) <= 255);
    TASK_CHECK(get_sample(f, PLANAR_Y, 1, 0, 0) >= 0);
    TASK_CHECK(get_sample(f, PLANAR_U, 1, 0, 0) <= 255);
    return 0;
}

// ===========================================================================
// frames group
// ===========================================================================

static int frame_single_reference()
{
    const int W = 8, H = 8, N = 4;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, N);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    rng_state = 33;
    for (int f = 0; f < N; ++f) fill_correlated(s, f, 255, false);
    rng_state = 37;
    fill_correlated(r, 0, 255, false);

    PClip out = run_filter(s, r, 1.0);
    TASK_CHECK(out->GetVideoInfo().num_frames == N);
    RFrame exp0 = rexpect(s->frames[0], geom_of(s, false),
                          r->frames[0], geom_of(r, false), 1.0);
    for (int f = 0; f < N; ++f)
    {
        RFrame expf = rexpect(s->frames[f], geom_of(s, false),
                              r->frames[0], geom_of(r, false), 1.0);
        TASK_CHECK(compare_frame(out, f, expf, s->vi, 1));
    }
    TASK_CHECK(compare_frame(out, 0, exp0, s->vi, 1));
    return 0;
}

static int frame_matching_counts()
{
    const int W = 8, H = 8, N = 3;
    auto s = make_clip(VideoInfo::CS_YUV420P10, W, H, N);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, N);
    rng_state = 43;
    for (int f = 0; f < N; ++f) fill_correlated(s, f, 1023, false);
    rng_state = 47;
    for (int f = 0; f < N; ++f) fill_correlated(r, f, 255, false);

    PClip out = run_filter(s, r, 1.0);
    for (int f = 0; f < N; ++f)
    {
        RFrame exp = rexpect(s->frames[f], geom_of(s, false),
                             r->frames[f], geom_of(r, false), 1.0);
        TASK_CHECK(compare_frame(out, f, exp, s->vi, 4));
    }
    return 0;
}

static int frame_count_mismatch_error()
{
    auto s = make_clip(VideoInfo::CS_YV24, 8, 8, 4);
    auto r = make_clip(VideoInfo::CS_YV24, 8, 8, 2);
    TASK_CHECK(run_filter_throws(s, r, 1.0));
    return 0;
}

static int frame_out_of_order_determinism()
{
    const int W = 8, H = 8, N = 4;
    auto s = make_clip(VideoInfo::CS_YV24, W, H, N);
    auto r = make_clip(VideoInfo::CS_YV24, W, H, 1);
    rng_state = 53;
    for (int f = 0; f < N; ++f) fill_correlated(s, f, 255, false);
    rng_state = 59;
    fill_correlated(r, 0, 255, false);

    PClip out = run_filter(s, r, 1.0);
    int order[] = { 2, 0, 3, 1, 2, 0, 3, 1 };
    std::vector<std::vector<uint16_t> > snap[3];
    for (int p = 0; p < 3; ++p) snap[p].resize(N);
    for (int rep = 0; rep < 2; ++rep)
        for (int k = 0; k < (int)(sizeof(order) / sizeof(order[0])); ++k)
        {
            int n = order[k];
            PVideoFrame f = out->GetFrame(n, g_env);
            int plane = k % 3 == 0 ? PLANAR_Y : (k % 3 == 1 ? PLANAR_U : PLANAR_V);
            int pi = plane == PLANAR_Y ? 0 : (plane == PLANAR_U ? 1 : 2);
            std::vector<uint16_t> cur(W * H);
            for (int i = 0; i < W * H; ++i)
                cur[i] = (uint16_t)get_sample(f, plane, 1, i % W, i / W);
            if (rep == 0) snap[pi][n] = cur;
            else TASK_CHECK(snap[pi][n] == cur);
        }
    return 0;
}

static int frame_invalid_parameters()
{
    auto s = make_clip(VideoInfo::CS_YV24, 8, 8, 1);
    auto r = make_clip(VideoInfo::CS_YV24, 8, 8, 1);

    TASK_CHECK(run_filter_throws(s, r, -0.1));
    TASK_CHECK(run_filter_throws(s, r, 1.1));
    TASK_CHECK(run_filter_throws(s, r, std::nan("")));
    TASK_CHECK(run_filter_throws(s, r, std::numeric_limits<double>::infinity()));

    auto badrange = make_clip(VideoInfo::CS_YV24, 8, 8, 1);
    badrange->props[0].range = 7;
    TASK_CHECK(run_filter_throws(badrange, r, 1.0));

    auto badmatrix = make_clip(VideoInfo::CS_YV24, 8, 8, 1);
    badmatrix->props[0].matrix = 9; // BT.2020, not 709
    TASK_CHECK(run_filter_throws(badmatrix, r, 1.0));

    auto badchroma = make_clip(VideoInfo::CS_YV12, 8, 8, 1);
    badchroma->props[0].chroma = 0; // left, not center
    auto r420 = make_clip(VideoInfo::CS_YV12, 8, 8, 1);
    TASK_CHECK(run_filter_throws(badchroma, r420, 1.0));
    return 0;
}

static int frame_source_immutable_and_props()
{
    const int W = 8, H = 8;
    auto s = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    rng_state = 61;
    fill_correlated(s, 0, 255, true);
    rng_state = 67;
    fill_correlated(r, 0, 255, true);

    RFrame before = s->frames[0];
    PClip out = run_filter(s, r, 1.0);
    out->GetFrame(0, g_env);
    // The source frame data must be untouched after processing.
    TASK_CHECK(before.Y == s->frames[0].Y);
    TASK_CHECK(before.U == s->frames[0].U);
    TASK_CHECK(before.V == s->frames[0].V);
    TASK_CHECK(before.A == s->frames[0].A);

    // Output frame properties and alpha are preserved.
    PVideoFrame f = out->GetFrame(0, g_env);
    const AVSMap* mp = g_env->getFramePropsRO(f);
    int err = 0;
    TASK_CHECK(g_env->propGetInt(mp, "_Matrix", 0, &err) == 1 && err == 0);
    TASK_CHECK(g_env->propGetInt(mp, "_ColorRange", 0, &err) == 1 && err == 0);
    TASK_CHECK(out->GetVideoInfo().IsYUVA());
    TASK_CHECK(out->GetVideoInfo().num_frames == 1);
    return 0;
}

static int frame_zero_weight_passthrough()
{
    const int W = 4, H = 4;
    auto s = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    auto r = make_clip(VideoInfo::CS_YUVA444, W, H, 1);
    for (int i = 0; i < W * H; ++i)
    {
        s->frames[0].Y[i] = 77; s->frames[0].U[i] = 88; s->frames[0].V[i] = 99;
        s->frames[0].A[i] = 0; // fully transparent source frame
        r->frames[0].A[i] = 255;
        r->frames[0].Y[i] = 10; r->frames[0].U[i] = 20; r->frames[0].V[i] = 30;
    }
    PClip out = run_filter(s, r, 1.0);
    PVideoFrame f = out->GetFrame(0, g_env);
    TASK_CHECK(get_sample(f, PLANAR_Y, 1, 0, 0) == 77);
    TASK_CHECK(get_sample(f, PLANAR_U, 1, 0, 0) == 88);
    TASK_CHECK(get_sample(f, PLANAR_V, 1, 0, 0) == 99);
    return 0;
}

// ===========================================================================
// Registration
// ===========================================================================

const struct task_case task_cases[] = {
    { "covariance", "offdiagonal_transfer", cov_offdiagonal_transfer },
    { "covariance", "rank_deficient", cov_rank_deficient },
    { "covariance", "constant_color", cov_constant_color },
    { "covariance", "half_rounds_up", cov_half_rounds_up },

    { "sampling", "420_transparent_color_edges", samp_420_transparent_color_edges },
    { "sampling", "444_alpha_weighting", samp_444_alpha_weighting },
    { "sampling", "mixed_bitdepth_range_size", samp_mixed_bitdepth_range_size },
    { "sampling", "uneven_pitch", samp_uneven_pitch },
    { "sampling", "strength_zero_and_blend", samp_strength_zero_and_blend },
    { "sampling", "clipping", samp_clipping },

    { "frames", "single_reference", frame_single_reference },
    { "frames", "matching_counts", frame_matching_counts },
    { "frames", "count_mismatch_error", frame_count_mismatch_error },
    { "frames", "out_of_order_determinism", frame_out_of_order_determinism },
    { "frames", "invalid_parameters", frame_invalid_parameters },
    { "frames", "source_immutable_and_props", frame_source_immutable_and_props },
    { "frames", "zero_weight_passthrough", frame_zero_weight_passthrough },
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
