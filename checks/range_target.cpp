/*
 * range_target.cpp - range / perspective / window checks for the 32-bit
 * bounded-range fix in micro-gl's 3D production rasterizer.
 *
 * This file is compiled together with task_support/driver.c (which provides
 * main) and registers the three groups required by task_support/run.sh:
 *   ranges      - real 32/640/1024 canvases, both 32-bit options, z8/z16
 *   perspective - independent double barycentric reference, varied w,
 *                 non-constant color/UV, tilted depth, occlusion and the
 *                 shipped color_shader<Q<12>> / sampler_shader<Q<12>>
 *   windows     - offset/unequal tiles vs one full draw, shared edges, winding
 *                 and culling, near/side clipping fan, depth-off callbacks,
 *                 small integer scene and the 64-bit control path
 *
 * It deliberately does not define main.
 */
#include <task_support/check.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include <microgl/canvas.h>
#include <microgl/math/matrix_4x4.h>
#include <microgl/bitmaps/bitmap.h>
#include <microgl/pixel_coders/RGB888_PACKED_32.h>
#include <microgl/z_buffer.h>
#include <microgl/shaders/flat_color_shader.h>
#include <microgl/shaders/color_shader.h>
#include <microgl/shaders/sampler_shader.h>
#include <microgl/samplers/texture.h>
#include <microgl/math/non_std_q_math.h>

namespace {

using namespace microgl;
using microgl::blendmode::Normal;
using microgl::porterduff::None;
using microtess::triangles::face_culling;
using microtess::triangles::indices;

using Coder = microgl::coder::RGB888_PACKED_32;
// NOTE: bitmap<> and canvas<> are declared at global scope in the upstream
// headers (the witnesses use them unqualified after `using namespace microgl`).
using Bmp = bitmap<Coder>;
using CanvasFree = canvas<Bmp, CANVAS_OPT_32_BIT_FREE>;
using CanvasGuard = canvas<Bmp, CANVAS_OPT_32_BIT>;
using Canvas64 = canvas<Bmp, CANVAS_OPT_64_BIT>;

using Q12 = Q<12>;
using Rgba8880 = microgl::rgba_t<8, 8, 8, 0>;
using FlatShader = shading::flat_color_shader<float, Rgba8880>;

struct RGB {
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const RGB &o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!=(const RGB &o) const { return !(*this == o); }
};

static std::vector<RGB> readRgb(const Bmp &bmp, int W, int H) {
    std::vector<RGB> out(size_t(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            color_t p{};
            bmp.decode(x, y, p);
            out[size_t(y) * W + x] = RGB{p.r, p.g, p.b};
        }
    return out;
}

template<class ZBuf>
static std::vector<uint32_t> readZ(const ZBuf &z, int W, int H) {
    std::vector<uint32_t> out(size_t(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            out[size_t(y) * W + x] = uint32_t(z(x, y));
    return out;
}

static int countColor(const std::vector<RGB> &img, RGB c, int *atLeast = nullptr) {
    int n = 0;
    for (const RGB &p : img) if (p.r == c.r && p.g == c.g && p.b == c.b) ++n;
    if (atLeast) *atLeast = n;
    return n;
}

static int countNonBlack(const std::vector<RGB> &img) {
    int n = 0;
    for (const RGB &p : img) if (p.r || p.g || p.b) ++n;
    return n;
}

/* ---------------------------------------------------------------------------
 * Independent double-precision barycentric reference.
 *
 * The reference works directly from the homogeneous clip vertices (promoted
 * to double), repeats the NDC divide + viewport transform with the same
 * convention as the production pipeline, and rasterizes pixel-center samples
 * with exact double barycentric coordinates. Perspective attributes use
 * 1/w correction; depth is the affine screen-barycentric interpolation.
 * ------------------------------------------------------------------------- */

struct DVert {
    double x, y, z, w;          // homogeneous clip
    double r = 0, g = 0, b = 0; // color channels (byte units)
    double u = 0, v = 0;        // texture coordinates
};

struct DSample {
    bool inside = false;
    double l0 = 0, l1 = 0, l2 = 0; // screen bary for v0,v1,v2
    double cr = 0, cg = 0, cb = 0; // expected color
    double uvx = 0, uvy = 0;       // expected (perspective-correct) UV
    double zcode = 0;              // expected depth code (buffer units)
};

struct DRef {
    int W, H;
    std::vector<DVert> v;
    bool perspective = true;
    double zmax = 65535.0;

    DRef(int w, int h, std::vector<DVert> verts, bool persp = true, double zm = 65535.0)
        : W(w), H(h), v(std::move(verts)), perspective(persp), zmax(zm) {}

    // viewport transform mirroring canvas.tpp (default depth range 0..1)
    static void toScreen(const DVert &q, int W, int H, double &sx, double &sy, double &zv) {
        double nx = q.x / q.w, ny = q.y / q.w, nz = q.z / q.w;
        sx = ((nx + 1.0) * W) / 2.0;
        sy = double(H) - ((ny + 1.0) * H) / 2.0;
        zv = 0.0 + (nz + 1.0) * 0.5; // drn=0,drf=1 -> range=0.5
    }

    DSample sampleAt(int px, int py) const {
        DSample s;
        double sx[3], sy[3], zv[3];
        for (int i = 0; i < 3; ++i) toScreen(v[i], W, H, sx[i], sy[i], zv[i]);
        double px_ = px + 0.5, py_ = py + 0.5;
        double ax = sx[0], ay = sy[0], bx = sx[1], by = sy[1], cx = sx[2], cy = sy[2];
        double v0x = cx - ax, v0y = cy - ay;
        double v1x = bx - ax, v1y = by - ay;
        double v2x = px_ - ax, v2y = py_ - ay;
        double d00 = v0x * v0x + v0y * v0y;
        double d01 = v0x * v1x + v0y * v1y;
        double d02 = v0x * v2x + v0y * v2y;
        double d11 = v1x * v1x + v1y * v1y;
        double d12 = v1x * v2x + v1y * v2y;
        double den = d00 * d11 - d01 * d01;
        if (std::fabs(den) < 1e-12) return s;
        // Solve P-A = l1*(B-A) + l2*(C-A). With d00=(C-A)^2, d01=(C-A).(B-A),
        // d11=(B-A)^2 the C-weight is (d11*d02-d01*d12)/den and the B-weight
        // is (d00*d12-d01*d02)/den (the two formulas are easy to swap).
        s.l2 = (d11 * d02 - d01 * d12) / den; // weight of v[2] (C)
        s.l1 = (d00 * d12 - d01 * d02) / den; // weight of v[1] (B)
        s.l0 = 1.0 - s.l1 - s.l2;             // weight of v[0] (A)
        const double eps = 1e-7;
        s.inside = s.l0 >= -eps && s.l1 >= -eps && s.l2 >= -eps;
        if (!s.inside) return s;
        double l[3] = {s.l0, s.l1, s.l2};
        if (perspective) {
            double invW[3] = {1.0 / v[0].w, 1.0 / v[1].w, 1.0 / v[2].w};
            double denW = l[0] * invW[0] + l[1] * invW[1] + l[2] * invW[2];
            auto perspAttr = [&](double DVert::*member) {
                double num = 0;
                for (int i = 0; i < 3; ++i) num += l[i] * invW[i] * (v[i].*member);
                return num / denW;
            };
            s.cr = perspAttr(&DVert::r);
            s.cg = perspAttr(&DVert::g);
            s.cb = perspAttr(&DVert::b);
            s.uvx = perspAttr(&DVert::u);
            s.uvy = perspAttr(&DVert::v);
        } else {
            s.cr = l[0] * v[0].r + l[1] * v[1].r + l[2] * v[2].r;
            s.cg = l[0] * v[0].g + l[1] * v[1].g + l[2] * v[2].g;
            s.cb = l[0] * v[0].b + l[1] * v[1].b + l[2] * v[2].b;
            s.uvx = l[0] * v[0].u + l[1] * v[1].u + l[2] * v[2].u;
            s.uvy = l[0] * v[0].v + l[1] * v[1].v + l[2] * v[2].v;
        }
        // depth is always screen-affine, using the same vertex code quantization
        // as the production setup (truncation of zview*zmax).
        double zc[3];
        for (int i = 0; i < 3; ++i) {
            double zview = 0.0 + (v[i].z / v[i].w + 1.0) * 0.5;
            zc[i] = std::floor(zview * zmax + 1e-9);
        }
        s.zcode = l[0] * zc[0] + l[1] * zc[1] + l[2] * zc[2];
        return s;
    }
};

/* Memory checker texture: cells x cells checker blocks over a TW x TH bitmap. */
static Bmp makeCheckerTexture(int TW, int TH, int cellsX, int cellsY,
                              color_t c1 = color_t{232, 224, 196, 255},
                              color_t c2 = color_t{24, 32, 88, 255}) {
    Bmp tex(TW, TH);
    for (int y = 0; y < TH; ++y)
        for (int x = 0; x < TW; ++x) {
            int cx = (x * cellsX) / TW;
            int cy = (y * cellsY) / TH;
            tex.writeColor(x, y, ((cx + cy) & 1) ? c2 : c1);
        }
    return tex;
}

// Independent nearest-sampler expectation mirroring texture<Nearest> at
// precision high (15 bits), including Repeat wrapping of the 15-bit coord.
static RGB expectedChecker(const Bmp &tex, double uvx, double uvy, bool repeat) {
    const int bits = 15;
    int u = int(std::floor(uvx * double(1 << bits)));
    int v = int(std::floor(uvy * double(1 << bits)));
    if (repeat) {
        int mask = (1 << bits) - 1;
        u = u & mask;
        v = v & mask;
    } else {
        u = std::max(0, std::min((1 << bits), u));
        v = std::max(0, std::min((1 << bits), v));
    }
    const int half = 1 << (bits - 1);
    int tx = (int(tex.width() - 1) * u + half) >> bits;
    int ty = (int(tex.height() - 1) * v + half) >> bits;
    tx = std::max(0, std::min(tex.width() - 1, tx));
    ty = std::max(0, std::min(tex.height() - 1, ty));
    color_t c{};
    tex.decode(ty * tex.width() + tx, c);
    return RGB{c.r, c.g, c.b};
}

/* ---------------------------------------------------------------------------
 * Test shader: fully controllable homogeneous vertices, interpolated color
 * and UV, optional texture sampling and a fragment callback counter. Its
 * interpolate is templated on the bary integer type so it also works with the
 * int64 rint of the 64-bit canvas option.
 * ------------------------------------------------------------------------- */
struct TestShader {
    using number = float;
    using rgba = Rgba8880;

    struct vertex_attributes {
        vertex4<float> pos{0, 0, 0, 1};
        color_t color{255, 0, 0, 255};
        vertex2<float> uv{0, 0};
    };

    struct varying {
        color_t color{255, 0, 0, 255};
        vertex2<float> uv{0, 0};

        template<class B>
        void interpolate(const varying &a, const varying &b2, const varying &c,
                         const vertex4<B> &bary) {
            float bw = bary.w != 0 ? float(bary.w) : 1.0f;
            auto ch = [&](int ca, int cb, int cc) -> uint8_t {
                float val = (float(ca) * float(bary.x) + float(cb) * float(bary.y) +
                             float(cc) * float(bary.z)) / bw;
                val = std::max(0.0f, std::min(255.0f, val));
                return uint8_t(std::lround(val));
            };
            color.r = ch(a.color.r, b2.color.r, c.color.r);
            color.g = ch(a.color.g, b2.color.g, c.color.g);
            color.b = ch(a.color.b, b2.color.b, c.color.b);
            color.a = 255;
            uv.x = (a.uv.x * float(bary.x) + b2.uv.x * float(bary.y) + c.uv.x * float(bary.z)) / bw;
            uv.y = (a.uv.y * float(bary.x) + b2.uv.y * float(bary.y) + c.uv.y * float(bary.z)) / bw;
        }
    };

    matrix_4x4<float> matrix; // unused: vertex returns the homogeneous pos directly
    sampling::texture<Bmp> *tex = nullptr;
    bool textured = false;
    unsigned long long calls = 0;

    inline vertex4<float> vertex(const vertex_attributes &at, varying &out) {
        out.color = at.color;
        out.uv = at.uv;
        return at.pos;
    }

    inline color_t fragment(const varying &in) {
        ++calls;
        if (textured && tex) {
            color_t c{};
            sampling::sample(*tex, in.uv.x, in.uv.y, microgl::precision::high, c);
            return c;
        }
        return in.color;
    }
};

static TestShader::vertex_attributes makeAttr(float x, float y, float z, float w,
                                              RGB col, float u = 0.f, float vv = 0.f) {
    TestShader::vertex_attributes a;
    a.pos = vertex4<float>{x, y, z, w};
    a.color = color_t{col.r, col.g, col.b, 255};
    a.uv = vertex2<float>{u, vv};
    return a;
}

/* Scene geometry shared by several cases: the task's range witness triangle. */
static void witnessAttrsFlat(FlatShader::vertex_attributes &a,
                             FlatShader::vertex_attributes &b,
                             FlatShader::vertex_attributes &d) {
    using S = shading::flat_color_shader<float, Rgba8880>;
    a = S::vertex_attributes{}; b = S::vertex_attributes{}; d = S::vertex_attributes{};
    a.point = vertex3<float>{-0.9f, -0.9f, 0.5f};
    b.point = vertex3<float>{0.9f, -0.9f, 0.5f};
    d.point = vertex3<float>{0.0f, 0.9f, 0.5f};
}

/* ===========================================================================
 * ranges group
 * ========================================================================= */

template<class CanvasT, int ZB>
struct MatrixResult {
    bool centerColor = false;
    uint32_t centerZ = 0;
    int covered = 0;
    int zBad = 0;
    int colorBad = 0;
};

template<class CanvasT, int ZB>
static MatrixResult<CanvasT, ZB> runWitnessMatrix(int n) {
    MatrixResult<CanvasT, ZB> res;
    CanvasT c(n, n);
    z_buffer<ZB> z(n, n);
    c.clear({0, 0, 0, 255});
    FlatShader s;
    s.color = {180, 20, 40, 255};
    s.matrix.identity();
    FlatShader::vertex_attributes a, b, d;
    witnessAttrsFlat(a, b, d);
    c.template drawTriangle<Normal, None<>, false, true, true>(
        s, n, n, a, b, d, 255, face_culling::none, &z);

    color_t pc{};
    c.bitmapCanvas().decode(n / 2, n / 2, pc);
    res.centerColor = (pc.r == 180 && pc.g == 20 && pc.b == 40);
    res.centerZ = uint32_t(z(n / 2, n / 2));

    std::vector<RGB> img = readRgb(c.bitmapCanvas(), n, n);
    std::vector<uint32_t> zimg = readZ(z, n, n);
    const uint32_t zExpected = ZB == 16 ? 49151u : 191u;
    const uint32_t zTol = ZB == 16 ? 3u : 1u;
    for (int i = 0; i < n * n; ++i) {
        const RGB &p = img[i];
        if (p.r == 180 && p.g == 20 && p.b == 40) ++res.covered;
        else if (p.r || p.g || p.b) ++res.colorBad;
        // every covered sample has constant vertex depth (z=0.5 ndc -> 0.75)
        if (p.r == 180 && p.g == 20 && p.b == 40) {
            uint32_t dz = zimg[i] > zExpected ? zimg[i] - zExpected : zExpected - zimg[i];
            if (dz > zTol) ++res.zBad;
        }
    }
    return res;
}

static int case_ranges_matrix_32() {
    TASK_CHECK((runWitnessMatrix<CanvasFree, 8>(32).centerColor));
    {
        auto r16 = runWitnessMatrix<CanvasFree, 16>(32);
        TASK_CHECK(r16.centerColor);
        TASK_CHECK(std::abs(int(r16.centerZ) - 49151) <= 3);
        TASK_CHECK(r16.zBad == 0);
        TASK_CHECK(r16.colorBad == 0);
        TASK_CHECK(r16.covered > 300 && r16.covered < 520);
        auto r8 = runWitnessMatrix<CanvasFree, 8>(32);
        TASK_CHECK(std::abs(int(r8.centerZ) - 191) <= 1);
        TASK_CHECK(r8.zBad == 0);
    }
    {
        auto g16 = runWitnessMatrix<CanvasGuard, 16>(32);
        TASK_CHECK(g16.centerColor && g16.zBad == 0 && g16.colorBad == 0);
        auto g8 = runWitnessMatrix<CanvasGuard, 8>(32);
        TASK_CHECK(g8.centerColor && g8.zBad == 0 && g8.colorBad == 0);
    }
    std::printf("ranges 32x32 matrix ok\n");
    return 0;
}

static int case_ranges_matrix_640() {
    for (int opt = 0; opt < 2; ++opt) {
        if (opt == 0) {
            auto r16 = runWitnessMatrix<CanvasFree, 16>(640);
            TASK_CHECK(r16.centerColor);
            TASK_CHECK(std::abs(int(r16.centerZ) - 49151) <= 3);
            TASK_CHECK(r16.zBad == 0);
            TASK_CHECK(r16.colorBad == 0);
            TASK_CHECK(r16.covered > 150000 && r16.covered < 200000);
            auto r8 = runWitnessMatrix<CanvasFree, 8>(640);
            TASK_CHECK(r8.centerColor);
            TASK_CHECK(std::abs(int(r8.centerZ) - 191) <= 1);
            TASK_CHECK(r8.zBad == 0);
        } else {
            auto r16 = runWitnessMatrix<CanvasGuard, 16>(640);
            TASK_CHECK(r16.centerColor);
            TASK_CHECK(std::abs(int(r16.centerZ) - 49151) <= 3);
            TASK_CHECK(r16.zBad == 0);
            TASK_CHECK(r16.colorBad == 0);
            auto r8 = runWitnessMatrix<CanvasGuard, 8>(640);
            TASK_CHECK(r8.centerColor);
            TASK_CHECK(std::abs(int(r8.centerZ) - 191) <= 1);
            TASK_CHECK(r8.zBad == 0);
        }
    }
    std::printf("ranges 640x640 matrix ok\n");
    return 0;
}

static int case_ranges_matrix_1024() {
    for (int opt = 0; opt < 2; ++opt) {
        if (opt == 0) {
            auto r16 = runWitnessMatrix<CanvasFree, 16>(1024);
            TASK_CHECK(r16.centerColor);
            TASK_CHECK(std::abs(int(r16.centerZ) - 49151) <= 3);
            TASK_CHECK(r16.zBad == 0);
            TASK_CHECK(r16.colorBad == 0);
            TASK_CHECK(r16.covered > 390000 && r16.covered < 470000);
            auto r8 = runWitnessMatrix<CanvasFree, 8>(1024);
            TASK_CHECK(r8.centerColor);
            TASK_CHECK(std::abs(int(r8.centerZ) - 191) <= 1);
            TASK_CHECK(r8.zBad == 0);
        } else {
            auto r16 = runWitnessMatrix<CanvasGuard, 16>(1024);
            TASK_CHECK(r16.centerColor);
            TASK_CHECK(std::abs(int(r16.centerZ) - 49151) <= 3);
            TASK_CHECK(r16.zBad == 0);
            TASK_CHECK(r16.colorBad == 0);
            auto r8 = runWitnessMatrix<CanvasGuard, 8>(1024);
            TASK_CHECK(r8.centerColor);
            TASK_CHECK(std::abs(int(r8.centerZ) - 191) <= 1);
            TASK_CHECK(r8.zBad == 0);
        }
    }
    std::printf("ranges 1024x1024 matrix under UBSan ok\n");
    return 0;
}

static int case_ranges_64bit_control() {
    const int n = 1024;
    Canvas64 c(n, n);
    z_buffer<16> z(n, n);
    c.clear({0, 0, 0, 255});
    FlatShader s;
    s.color = {180, 20, 40, 255};
    s.matrix.identity();
    FlatShader::vertex_attributes a, b, d;
    witnessAttrsFlat(a, b, d);
    c.template drawTriangle<Normal, None<>, false, true, true>(
        s, n, n, a, b, d, 255, face_culling::none, &z);
    color_t pc{};
    c.bitmapCanvas().decode(n / 2, n / 2, pc);
    TASK_CHECK(pc.r == 180 && pc.g == 20 && pc.b == 40);
    TASK_CHECK(std::abs(int(z(n / 2, n / 2)) - 49151) <= 3);
    int covered = 0;
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), n, n);
    for (const RGB &p : img) if (p.r == 180 && p.g == 20 && p.b == 40) ++covered;
    TASK_CHECK(covered > 390000 && covered < 470000);
    std::printf("ranges 64-bit 1024 control ok covered=%d\n", covered);
    return 0;
}

/* ===========================================================================
 * perspective group
 * ========================================================================= */

// Aggregate comparison of a rendered RGB/z image against a DRef over a grid
// of safely-interior pixel centers. Returns the number of sampled points and
// reports maxima through the out parameters.
struct RefCheck {
    int samples = 0;
    int maxR = 0, maxG = 0, maxB = 0;
    int maxZ = 0;
};

template<class CanvasT, class ZBuf>
static RefCheck compareAgainstRef(const CanvasT &c, const ZBuf &z,
                                  const DRef &ref, int step = 7,
                                  double minLambda = 0.13) {
    RefCheck rc;
    const int W = ref.W, H = ref.H;
    for (int y = 6; y < H - 6; y += step) {
        for (int x = 6; x < W - 6; x += step) {
            DSample s = ref.sampleAt(x, y);
            if (!s.inside) continue;
            if (s.l0 < minLambda || s.l1 < minLambda || s.l2 < minLambda) continue;
            color_t p{};
            c.bitmapCanvas().decode(x, y, p);
            rc.maxR = std::max(rc.maxR, std::abs(int(p.r) - int(std::lround(s.cr))));
            rc.maxG = std::max(rc.maxG, std::abs(int(p.g) - int(std::lround(s.cg))));
            rc.maxB = std::max(rc.maxB, std::abs(int(p.b) - int(std::lround(s.cb))));
            uint32_t zc = uint32_t(z(x, y));
            rc.maxZ = std::max(rc.maxZ, std::abs(int(zc) - int(std::lround(s.zcode))));
            ++rc.samples;
        }
    }
    return rc;
}

static int case_persp_w_color_depth() {
    const int W = 640, H = 480;
    // Three fully inside-frustum homogeneous vertices with different w and a
    // tilted depth plane. Input contract: w in [0.25,4], z in [-w,w].
    std::vector<DVert> dv = {
        {-0.45, -0.45, 0.30, 0.50, 220, 30, 40},   // w=0.5 -> ndc(-.9,-.9,.6)
        { 0.90, -0.90, 0.50, 1.00,  40, 200, 60},  // w=1
        { 0.00,  1.80, 1.00, 2.00,  40, 60, 220},  // w=2 -> ndc(0,.9,.5)
    };
    DRef ref(W, H, dv, true, 65535.0);

    CanvasFree c(W, H);
    z_buffer<16> z(W, H);
    c.clear({0, 0, 0, 255});
    TestShader sh;
    sh.textured = false;
    TestShader::vertex_attributes a = makeAttr(-0.45f, -0.45f, 0.30f, 0.50f, {220, 30, 40});
    TestShader::vertex_attributes b = makeAttr( 0.90f, -0.90f, 0.50f, 1.00f, {40, 200, 60});
    TestShader::vertex_attributes d = makeAttr( 0.00f,  1.80f, 1.00f, 2.00f, {40, 60, 220});
    c.drawTriangle<Normal, None<>, false, true, true>(
        sh, W, H, a, b, d, 255, face_culling::none, &z);
    TASK_CHECK(sh.calls > 100000);

    RefCheck rc = compareAgainstRef(c, z, ref);
    std::printf("persp w/color/depth samples=%d maxRGB=%d,%d,%d maxZ=%d calls=%llu\n",
                rc.samples, rc.maxR, rc.maxG, rc.maxB, rc.maxZ,
                (unsigned long long)sh.calls);
    TASK_CHECK(rc.samples >= 120);
    TASK_CHECK(rc.maxR <= 2 && rc.maxG <= 2 && rc.maxB <= 2);
    TASK_CHECK(rc.maxZ <= 3);

    // 8-bit depth on the same geometry must stay within 1 code.
    CanvasFree c8(W, H);
    z_buffer<8> z8(W, H);
    c8.clear({0, 0, 0, 255});
    TestShader sh8;
    c8.drawTriangle<Normal, None<>, false, true, true>(
        sh8, W, H, a, b, d, 255, face_culling::none, &z8);
    DRef ref8(W, H, dv, true, 255.0);
    RefCheck rc8 = compareAgainstRef(c8, z8, ref8, 7, 0.13);
    std::printf("persp z8 samples=%d maxZ=%d\n", rc8.samples, rc8.maxZ);
    TASK_CHECK(rc8.samples >= 120);
    TASK_CHECK(rc8.maxZ <= 1);
    return 0;
}

static int case_persp_occlusion() {
    const int W = 320, H = 320;
    CanvasFree c(W, H);
    z_buffer<16> z(W, H);
    c.clear({0, 0, 0, 255});
    TestShader sh;
    // far triangle: constant ndc z ~ 0.75 -> code ~49151, color blue
    TestShader::vertex_attributes far0 = makeAttr(-0.9f, -0.9f, 0.5f, 1.f, {0, 0, 250});
    TestShader::vertex_attributes far1 = makeAttr( 0.9f, -0.9f, 0.5f, 1.f, {0, 0, 250});
    TestShader::vertex_attributes far2 = makeAttr( 0.0f,  0.9f, 0.5f, 1.f, {0, 0, 250});
    // near triangle: constant ndc z = -0.5 -> view z 0.25 -> code 16383, red
    TestShader::vertex_attributes near0 = makeAttr(-0.55f, -0.55f, -0.5f, 1.f, {220, 20, 30});
    TestShader::vertex_attributes near1 = makeAttr( 0.55f, -0.55f, -0.5f, 1.f, {220, 20, 30});
    TestShader::vertex_attributes near2 = makeAttr( 0.0f,  0.55f, -0.5f, 1.f, {220, 20, 30});
    c.drawTriangle<Normal, None<>, false, true, true>(sh, W, H, far0, far1, far2, 255, face_culling::none, &z);
    c.drawTriangle<Normal, None<>, false, true, true>(sh, W, H, near0, near1, near2, 255, face_culling::none, &z);
    // overlap center must be the near red with near depth band
    color_t pc{};
    c.bitmapCanvas().decode(W / 2, H / 2, pc);
    TASK_CHECK(pc.r > 200 && pc.g < 60 && pc.b < 60);
    uint32_t zd = z(W / 2, H / 2);
    TASK_CHECK(zd > 15000 && zd < 18000);

    // reverse draw order: near first, far second must still keep near surface
    CanvasFree c2(W, H);
    z_buffer<16> z2(W, H);
    c2.clear({0, 0, 0, 255});
    TestShader sh2;
    c2.drawTriangle<Normal, None<>, false, true, true>(sh2, W, H, near0, near1, near2, 255, face_culling::none, &z2);
    c2.drawTriangle<Normal, None<>, false, true, true>(sh2, W, H, far0, far1, far2, 255, face_culling::none, &z2);
    color_t pc2{};
    c2.bitmapCanvas().decode(W / 2, H / 2, pc2);
    TASK_CHECK(pc2.r == pc.r && pc2.g == pc.g && pc2.b == pc.b);
    TASK_CHECK(z2(W / 2, H / 2) == zd);

    // the far-only band lies between the near triangle's base (screen y=248)
    // and the big far triangle's base (screen y=304); pick y=275 on the axis.
    color_t pf{};
    const int farOnlyY = int(H * 0.86); // 275 for H=320
    c.bitmapCanvas().decode(W / 2, farOnlyY, pf);
    TASK_CHECK(pf.b > 200 && pf.r < 60);
    TASK_CHECK(z(W / 2, farOnlyY) > 45000);
    std::printf("persp occlusion ok nearZ=%u farZ=%u\n", zd, uint32_t(z(W / 2, farOnlyY)));
    return 0;
}

static int case_persp_color_q12() {
    const int W = 640, H = 480;
    // Provided color_shader<Q<12>> with non-constant vertex colors and
    // negative coordinates (Q conversion must stay UB-free).
    using QShader = shading::color_shader<Q12, Rgba8880>;
    CanvasFree cq(W, H);
    z_buffer<16> zq(W, H);
    cq.clear({0, 0, 0, 255});
    QShader sq;
    sq.matrix.identity();
    QShader::vertex_attributes q0{}, q1{}, q2{};
    q0.point = vertex3<Q12>{Q12(-0.9f), Q12(-0.9f), Q12(0.5f)};
    q1.point = vertex3<Q12>{Q12( 0.9f), Q12(-0.9f), Q12(0.5f)};
    q2.point = vertex3<Q12>{Q12( 0.0f), Q12( 0.9f), Q12(0.5f)};
    q0.color = {200, 30, 40, 255};
    q1.color = {30, 190, 70, 255};
    q2.color = {40, 70, 220, 255};
    cq.drawTriangle<Normal, None<>, false, true, true>(
        sq, W, H, q0, q1, q2, 255, face_culling::none, &zq);

    // float twin with the same logical geometry/colors
    using FShader = shading::color_shader<float, Rgba8880>;
    CanvasFree cf(W, H);
    z_buffer<16> zf(W, H);
    cf.clear({0, 0, 0, 255});
    FShader sf;
    sf.matrix.identity();
    FShader::vertex_attributes f0{}, f1{}, f2{};
    f0.point = vertex3<float>{-0.9f, -0.9f, 0.5f};
    f1.point = vertex3<float>{ 0.9f, -0.9f, 0.5f};
    f2.point = vertex3<float>{ 0.0f,  0.9f, 0.5f};
    f0.color = {200, 30, 40, 255};
    f1.color = {30, 190, 70, 255};
    f2.color = {40, 70, 220, 255};
    cf.drawTriangle<Normal, None<>, false, true, true>(
        sf, W, H, f0, f1, f2, 255, face_culling::none, &zf);

    std::vector<DVert> dv = {
        {-0.9, -0.9, 0.5, 1.0, 200, 30, 40},
        { 0.9, -0.9, 0.5, 1.0,  30, 190, 70},
        { 0.0,  0.9, 0.5, 1.0,  40, 70, 220},
    };
    DRef ref(W, H, dv, false, 65535.0); // w=1 -> affine
    RefCheck rq = compareAgainstRef(cq, zq, ref, 7, 0.15);
    RefCheck rf = compareAgainstRef(cf, zf, ref, 7, 0.15);
    std::printf("persp color Q12 samples=%d maxQ=%d,%d,%d maxF=%d,%d,%d\n",
                rq.samples, rq.maxR, rq.maxG, rq.maxB, rf.maxR, rf.maxG, rf.maxB);
    TASK_CHECK(rq.samples >= 120 && rf.samples >= 120);
    TASK_CHECK(rq.maxR <= 2 && rq.maxG <= 2 && rq.maxB <= 2);
    TASK_CHECK(rf.maxR <= 2 && rf.maxG <= 2 && rf.maxB <= 2);

    // direct Q vs float agreement over the same safe interior grid
    int qfMax = 0, qfSamples = 0;
    std::vector<RGB> iq = readRgb(cq.bitmapCanvas(), W, H);
    std::vector<RGB> iff = readRgb(cf.bitmapCanvas(), W, H);
    for (int y = 6; y < H - 6; y += 7)
        for (int x = 6; x < W - 6; x += 7) {
            DSample s = ref.sampleAt(x, y);
            if (!s.inside || s.l0 < 0.15 || s.l1 < 0.15 || s.l2 < 0.15) continue;
            const RGB &a = iq[size_t(y) * W + x];
            const RGB &b = iff[size_t(y) * W + x];
            qfMax = std::max(qfMax, std::max({std::abs(int(a.r) - b.r),
                                              std::abs(int(a.g) - b.g),
                                              std::abs(int(a.b) - b.b)}));
            ++qfSamples;
        }
    TASK_CHECK(qfSamples >= 120);
    TASK_CHECK(qfMax <= 2);
    std::printf("persp color Q12-vs-float maxDiff=%d samples=%d\n", qfMax, qfSamples);
    return 0;
}

static int case_persp_sampler_q12_checker() {
    const int W = 640, H = 480;
    Bmp tex = makeCheckerTexture(64, 64, 4, 4);
    using Tex = sampling::texture<Bmp, sampling::texture_filter::NearestNeighboor,
                                  false, sampling::texture_wrap::Repeat>;
    Tex sam(&tex);

    // Provided sampler_shader<Q<12>> driving the in-memory checker texture.
    // UVs include a slightly negative coordinate to exercise the safe Q left
    // shift path; Repeat wrap makes the reference wrap identically.
    using QSShader = shading::sampler_shader<Q12, Tex>;
    CanvasFree cq(W, H);
    z_buffer<16> zq(W, H);
    cq.clear({0, 0, 0, 255});
    QSShader sq;
    sq.matrix.identity();
    sq.sampler = &sam;
    QSShader::vertex_attributes q0{}, q1{}, q2{};
    q0.point = vertex3<Q12>{Q12(-0.9f), Q12(-0.9f), Q12(0.5f)};
    q1.point = vertex3<Q12>{Q12( 0.9f), Q12(-0.9f), Q12(0.5f)};
    q2.point = vertex3<Q12>{Q12( 0.0f), Q12( 0.9f), Q12(0.5f)};
    q0.uv = vertex2<Q12>{Q12(-0.10f), Q12(0.15f)};
    q1.uv = vertex2<Q12>{Q12( 1.10f), Q12(0.15f)};
    q2.uv = vertex2<Q12>{Q12( 0.50f), Q12( 1.05f)};
    cq.drawTriangle<Normal, None<>, false, true, true>(
        sq, W, H, q0, q1, q2, 255, face_culling::none, &zq);

    using FSShader = shading::sampler_shader<float, Tex>;
    CanvasFree cf(W, H);
    z_buffer<16> zf(W, H);
    cf.clear({0, 0, 0, 255});
    FSShader sf;
    sf.matrix.identity();
    sf.sampler = &sam;
    FSShader::vertex_attributes f0{}, f1{}, f2{};
    f0.point = vertex3<float>{-0.9f, -0.9f, 0.5f};
    f1.point = vertex3<float>{ 0.9f, -0.9f, 0.5f};
    f2.point = vertex3<float>{ 0.0f,  0.9f, 0.5f};
    f0.uv = vertex2<float>{-0.10f, 0.15f};
    f1.uv = vertex2<float>{ 1.10f, 0.15f};
    f2.uv = vertex2<float>{ 0.50f, 1.05f};
    cf.drawTriangle<Normal, None<>, false, true, true>(
        sf, W, H, f0, f1, f2, 255, face_culling::none, &zf);

    std::vector<DVert> dv = {
        {-0.9, -0.9, 0.5, 1.0, 0, 0, 0, -0.10, 0.15},
        { 0.9, -0.9, 0.5, 1.0, 0, 0, 0,  1.10, 0.15},
        { 0.0,  0.9, 0.5, 1.0, 0, 0, 0,  0.50, 1.05},
    };
    DRef ref(W, H, dv, false, 65535.0);

    int qMatch = 0, fMatch = 0, qfMatch = 0, samples = 0;
    std::vector<RGB> iq = readRgb(cq.bitmapCanvas(), W, H);
    std::vector<RGB> iff = readRgb(cf.bitmapCanvas(), W, H);
    for (int y = 8; y < H - 8; y += 5) {
        for (int x = 8; x < W - 8; x += 5) {
            DSample s = ref.sampleAt(x, y);
            if (!s.inside || s.l0 < 0.12 || s.l1 < 0.12 || s.l2 < 0.12) continue;
            // keep samples well away from checker cell boundaries in UV space
            double u = s.uvx, v = s.uvy;
            auto frac = [](double t) { double f = t - std::floor(t); return std::min(f, 1.0 - f); };
            if (frac(u * 4.0) < 0.08 || frac(v * 4.0) < 0.08) continue;
            RGB expect = expectedChecker(tex, u, v, true);
            const RGB &pq = iq[size_t(y) * W + x];
            const RGB &pf = iff[size_t(y) * W + x];
            if (pq.r == expect.r && pq.g == expect.g && pq.b == expect.b) ++qMatch;
            if (pf.r == expect.r && pf.g == expect.g && pf.b == expect.b) ++fMatch;
            if (pq.r == pf.r && pq.g == pf.g && pq.b == pf.b) ++qfMatch;
            ++samples;
        }
    }
    std::printf("persp sampler Q12 checker samples=%d qMatch=%d fMatch=%d qfMatch=%d\n",
                samples, qMatch, fMatch, qfMatch);
    TASK_CHECK(samples >= 200);
    TASK_CHECK(qMatch == samples);
    TASK_CHECK(fMatch == samples);
    TASK_CHECK(qfMatch == samples);
    return 0;
}

/* ===========================================================================
 * windows group
 * ========================================================================= */

struct Tile { int ox, oy, tw, th; };

static std::vector<Tile> makeTiles640x480() {
    // unequal column widths and two row bands -> six tiles, last block
    // (209x223) is non-square and every origin is non-zero.
    const int xs[4] = {0, 199, 431, 640};
    const int ys[3] = {0, 257, 480};
    std::vector<Tile> t;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 3; ++i)
            t.push_back({xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j]});
    return t;
}

// Draw the w-varied textured scene into a fresh full canvas or into tiles and
// stitch the RGB/Z results. The shader's tex pointer and textured flag are
// configured by the caller. Returns fragment callback counts.
struct Stitched {
    std::vector<RGB> rgb;
    std::vector<uint32_t> z;
    unsigned long long calls = 0;
};

// In-range UVs for the default (wrap=None) nearest texture used by TestShader
// in the window/64-bit controls; the negative-UV + Repeat path is covered by
// the shipped sampler_shader<Q<12>> case.
static TestShader::vertex_attributes winAttrA() {
    return makeAttr(-0.45f, -0.45f, 0.30f, 0.50f, {220, 30, 40}, 0.10f, 0.15f);
}
static TestShader::vertex_attributes winAttrB() {
    return makeAttr( 0.90f, -0.90f, 0.50f, 1.00f, {40, 200, 60},  0.90f, 0.15f);
}
static TestShader::vertex_attributes winAttrD() {
    return makeAttr( 0.00f,  1.80f, 1.00f, 2.00f, {40, 60, 220},  0.50f, 0.95f);
}

template<class CanvasT>
static Stitched renderTiledOrFull(int W, int H, const std::vector<Tile> *tiles,
                                  TestShader &sh) {
    Stitched out;
    out.rgb.assign(size_t(W) * H, RGB{0, 0, 0});
    out.z.assign(size_t(W) * H, 0xffffffffu);
    if (!tiles) {
        CanvasT c(W, H);
        z_buffer<16> z(W, H);
        c.clear({0, 0, 0, 255});
        TestShader::vertex_attributes a = winAttrA();
        TestShader::vertex_attributes b = winAttrB();
        TestShader::vertex_attributes d = winAttrD();
        sh.calls = 0;
        c.template drawTriangle<Normal, None<>, false, true, true>(
            sh, W, H, a, b, d, 255, face_culling::none, &z);
        out.calls = sh.calls;
        out.rgb = readRgb(c.bitmapCanvas(), W, H);
        out.z = readZ(z, W, H);
    } else {
        for (const Tile &t : *tiles) {
            CanvasT c(t.tw, t.th);
            z_buffer<16> z(t.tw, t.th);
            c.clear({0, 0, 0, 255});
            c.updateCanvasWindow(t.ox, t.oy, t.tw, t.th);
            c.updateClipRect(t.ox, t.oy, t.ox + t.tw, t.oy + t.th);
            TestShader::vertex_attributes a = winAttrA();
            TestShader::vertex_attributes b = winAttrB();
            TestShader::vertex_attributes d = winAttrD();
            unsigned long long before = sh.calls;
            c.template drawTriangle<Normal, None<>, false, true, true>(
                sh, W, H, a, b, d, 255, face_culling::none, &z);
            out.calls += sh.calls - before;
            for (int ly = 0; ly < t.th; ++ly)
                for (int lx = 0; lx < t.tw; ++lx) {
                    color_t p{};
                    c.bitmapCanvas().decode(lx, ly, p);
                    int gx = t.ox + lx, gy = t.oy + ly;
                    out.rgb[size_t(gy) * W + gx] = RGB{p.r, p.g, p.b};
                    out.z[size_t(gy) * W + gx] = uint32_t(z(lx, ly));
                }
        }
    }
    return out;
}

static int case_windows_tiles_exact() {
    const int W = 640, H = 480;
    Bmp texBmp = makeCheckerTexture(64, 64, 4, 4);
    sampling::texture<Bmp> tex(&texBmp); // default wrap=None, UVs kept in [0,1]
    std::vector<Tile> tiles = makeTiles640x480();

    TestShader fullSh;
    fullSh.textured = true;
    fullSh.tex = &tex;
    Stitched full = renderTiledOrFull<CanvasFree>(W, H, nullptr, fullSh);

    TestShader tileSh;
    tileSh.textured = true;
    tileSh.tex = &tex;
    Stitched tiled = renderTiledOrFull<CanvasFree>(W, H, &tiles, tileSh);

    int rgbMismatch = 0, zMismatch = 0;
    for (int i = 0; i < W * H; ++i) {
        if (full.rgb[i].r != tiled.rgb[i].r || full.rgb[i].g != tiled.rgb[i].g ||
            full.rgb[i].b != tiled.rgb[i].b) ++rgbMismatch;
        if (full.z[i] != tiled.z[i]) ++zMismatch;
    }
    std::printf("windows tiles exact: rgbMismatch=%d zMismatch=%d fullCalls=%llu tileCalls=%llu\n",
                rgbMismatch, zMismatch, (unsigned long long)full.calls,
                (unsigned long long)tiled.calls);
    TASK_CHECK(rgbMismatch == 0);
    TASK_CHECK(zMismatch == 0);
    TASK_CHECK(full.calls == tiled.calls);
    TASK_CHECK(full.calls > 100000);

    // independent double reference on the same w+UV scene at safe samples;
    // the textured shader outputs the checker color, depth stays affine.
    std::vector<DVert> dv = {
        {-0.45, -0.45, 0.30, 0.50, 220, 30, 40, 0.10, 0.15},
        { 0.90, -0.90, 0.50, 1.00,  40, 200, 60, 0.90, 0.15},
        { 0.00,  1.80, 1.00, 2.00,  40, 60, 220, 0.50, 0.95},
    };
    DRef ref(W, H, dv, true, 65535.0);
    int zErr = 0, checkerOk = 0, samples = 0;
    for (int y = 8; y < H - 8; y += 6)
        for (int x = 8; x < W - 8; x += 6) {
            DSample s = ref.sampleAt(x, y);
            if (!s.inside || s.l0 < 0.12 || s.l1 < 0.12 || s.l2 < 0.12) continue;
            const RGB &p = full.rgb[size_t(y) * W + x];
            zErr = std::max(zErr, std::abs(int(full.z[size_t(y) * W + x]) - int(std::lround(s.zcode))));
            auto frac = [](double t) { double f = t - std::floor(t); return std::min(f, 1.0 - f); };
            if (frac(s.uvx * 4.0) >= 0.08 && frac(s.uvy * 4.0) >= 0.08) {
                RGB expect = expectedChecker(texBmp, s.uvx, s.uvy, false);
                if (p.r == expect.r && p.g == expect.g && p.b == expect.b) ++checkerOk;
                ++samples;
            }
        }
    std::printf("windows tile-vs-ref zErr=%d checkerOk=%d/%d\n", zErr, checkerOk, samples);
    TASK_CHECK(zErr <= 3);
    TASK_CHECK(samples >= 100);
    TASK_CHECK(checkerOk == samples);
    return 0;
}

static int case_windows_callback_depth_off() {
    const int W = 640, H = 480;
    CanvasFree c(W, H);
    c.clear({0, 0, 0, 255});
    TestShader sh;
    sh.textured = false;
    const RGB COL{12, 200, 160};
    TestShader::vertex_attributes a = makeAttr(-0.9f, -0.9f, 0.5f, 1.f, COL);
    TestShader::vertex_attributes b = makeAttr( 0.9f, -0.9f, 0.5f, 1.f, COL);
    TestShader::vertex_attributes d = makeAttr( 0.0f,  0.9f, 0.5f, 1.f, COL);
    // depth disabled AND nullptr depth buffer: exercises the null path.
    c.drawTriangle<Normal, None<>, false, true, false, TestShader, z_buffer<16>>(
        sh, W, H, a, b, d, 255, face_culling::none, nullptr);
    TASK_CHECK(sh.calls > 100000);
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), W, H);
    int colored = countColor(img, RGB{12, 200, 160});
    int nonBlack = countNonBlack(img);
    std::printf("windows depth-off callbacks=%llu colored=%d nonBlack=%d\n",
                (unsigned long long)sh.calls, colored, nonBlack);
    TASK_CHECK(uint64_t(sh.calls) == uint64_t(colored));
    TASK_CHECK(colored == nonBlack);
    return 0;
}

static int case_windows_shared_edge_quad() {
    const int W = 128, H = 128;
    CanvasFree c(W, H);
    z_buffer<16> z(W, H); // present but depth disabled by template flag
    c.clear({0, 0, 0, 255});
    TestShader sh;
    sh.textured = false;
    const RGB QCOL{12, 200, 160};
    // Rectangle screen [24,104] x [24,104] -> clip coords solved from the
    // production viewport mapping (exact in binary float for these values).
    TestShader::vertex_attributes v0 = makeAttr(-0.625f,  0.625f, 0.5f, 1.f, QCOL); // TL
    TestShader::vertex_attributes v1 = makeAttr( 0.625f,  0.625f, 0.5f, 1.f, QCOL); // TR
    TestShader::vertex_attributes v2 = makeAttr(-0.625f, -0.625f, 0.5f, 1.f, QCOL); // BL
    TestShader::vertex_attributes v3 = makeAttr( 0.625f, -0.625f, 0.5f, 1.f, QCOL); // BR
    TestShader::vertex_attributes verts[4] = {v0, v1, v2, v3};
    microtess::triangles::index idx[6] = {0, 2, 3, 0, 3, 1}; // TL-BL-BR + TL-BR-TR
    c.drawTriangles<Normal, None<>, false, true, false>(
        sh, W, H, verts, idx, 6, indices::TRIANGLES, face_culling::none, &z);
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), W, H);
    int colored = countColor(img, QCOL);
    std::printf("windows shared-edge quad callbacks=%llu colored=%d (expect 6400)\n",
                (unsigned long long)sh.calls, colored);
    // 80x80 pixel centers inside the integer rectangle; the shared diagonal is
    // partitioned by the original top-left rule so every sample is shaded once.
    TASK_CHECK(colored == 80 * 80);
    TASK_CHECK(uint64_t(sh.calls) == uint64_t(colored));
    for (int y = 24; y < 104; ++y)
        for (int x = 24; x < 104; ++x)
            TASK_CHECK(img[size_t(y) * W + x].r == QCOL.r &&
                       img[size_t(y) * W + x].g == QCOL.g &&
                       img[size_t(y) * W + x].b == QCOL.b);
    for (int x = 0; x < W; ++x) {
        TASK_CHECK(img[x].r == 0 && img[x].g == 0 && img[x].b == 0);
        TASK_CHECK(img[size_t(H - 1) * W + x].r == 0);
    }
    return 0;
}

static int case_windows_winding_culling() {
    const int N = 128;
    const RGB COL{180, 20, 40};
    auto orderAttrs = [&](bool reversed, TestShader::vertex_attributes &a,
                          TestShader::vertex_attributes &b,
                          TestShader::vertex_attributes &d) {
        auto A = makeAttr(-0.9f, -0.9f, 0.5f, 1.f, COL);
        auto B = makeAttr( 0.9f, -0.9f, 0.5f, 1.f, COL);
        auto C = makeAttr( 0.0f,  0.9f, 0.5f, 1.f, COL);
        if (!reversed) { a = A; b = B; d = C; }
        else { a = A; b = C; d = B; }
    };
    auto draw = [&](bool reversed, face_culling cul, bool depthOn) -> Stitched {
        (void)depthOn;
        CanvasFree c(N, N);
        z_buffer<16> z(N, N);
        c.clear({0, 0, 0, 255});
        TestShader sh;
        sh.textured = false;
        TestShader::vertex_attributes a, b, d;
        orderAttrs(reversed, a, b, d);
        c.drawTriangle<Normal, None<>, false, true, true>(
            sh, N, N, a, b, d, 255, cul, &z);
        Stitched st;
        st.rgb = readRgb(c.bitmapCanvas(), N, N);
        st.calls = sh.calls;
        return st;
    };
    // forward order has orient<0 (the pipeline labels it ccw)
    Stitched fCCW = draw(false, face_culling::ccw, true);
    TASK_CHECK(fCCW.calls == 0);
    TASK_CHECK(countNonBlack(fCCW.rgb) == 0);
    Stitched fCW = draw(false, face_culling::cw, true);
    TASK_CHECK(fCW.calls > 1000);
    TASK_CHECK(countColor(fCW.rgb, COL) == int(fCW.calls));
    Stitched fNone = draw(false, face_culling::none, true);
    TASK_CHECK(fNone.calls > 1000);
    // reversed order flips the sign
    Stitched rCW = draw(true, face_culling::cw, true);
    TASK_CHECK(rCW.calls == 0);
    Stitched rCCW = draw(true, face_culling::ccw, true);
    TASK_CHECK(rCCW.calls > 1000);
    Stitched rNone = draw(true, face_culling::none, true);
    TASK_CHECK(rNone.calls > 1000);
    // both windings with culling none must rasterize the same pixel set/colors
    TASK_CHECK(fNone.rgb == rNone.rgb);
    TASK_CHECK(fNone.calls == rNone.calls);
    std::printf("windows winding/culling ok fNone=%llu rNone=%llu\n",
                (unsigned long long)fNone.calls, (unsigned long long)rNone.calls);
    return 0;
}

/* Double-precision Sutherland-Hodgman clip against the six canonical planes
 * (mirrors homo_triangle_clipper) for the near-clip fan reference. */
struct ClipPoly {
    std::vector<DVert> p;
};

static double planeDot(int plane, const DVert &q) {
    switch (plane) {
        case 0: return q.x + q.w;       // left
        case 1: return q.w - q.x;       // right
        case 2: return q.y + q.w;       // bottom
        case 3: return q.w - q.y;       // top
        case 4: return q.z + q.w;       // near
        default: return q.w - q.z;      // far
    }
}

static DVert lerpD(const DVert &a, const DVert &b, double t) {
    DVert r;
    r.x = a.x + (b.x - a.x) * t; r.y = a.y + (b.y - a.y) * t;
    r.z = a.z + (b.z - a.z) * t; r.w = a.w + (b.w - a.w) * t;
    r.r = a.r + (b.r - a.r) * t; r.g = a.g + (b.g - a.g) * t;
    r.b = a.b + (b.b - a.b) * t; r.u = a.u + (b.u - a.u) * t; r.v = a.v + (b.v - a.v) * t;
    return r;
}

static ClipPoly clipTriangleDouble(DVert v0, DVert v1, DVert v2) {
    std::vector<DVert> list = {v0, v1, v2};
    for (int plane = 0; plane < 6; ++plane) {
        std::vector<DVert> in = std::move(list);
        std::vector<DVert> out;
        int n = int(in.size());
        for (int j = 0; j < n; ++j) {
            const DVert &fa = in[j];
            const DVert &sb = in[(j + 1) % n];
            double pa = planeDot(plane, fa), pb = planeDot(plane, sb);
            bool ia = pa >= 0.0, ib = pb >= 0.0;
            if (ia != ib) {
                double t = -pa / (pb - pa);
                out.push_back(lerpD(fa, sb, t));
                // crossing outside->inside: the second endpoint is inside and
                // must be emitted; crossing inside->outside emits only the
                // intersection (mirrors homo_triangle_clipper).
                if (!ia) out.push_back(sb);
            } else if (ia && ib) {
                out.push_back(sb);
            }
        }
        list = std::move(out);
        if (list.size() < 3) break;
    }
    return ClipPoly{list};
}

static int case_windows_near_clip_fan() {
    const int W = 640, H = 480;
    // Vertex 0 crosses the near plane (z=-1.5 < -w=-1); the clipper produces a
    // quad polygon -> a 2-triangle fan.
    std::vector<DVert> orig = {
        {-0.9, -0.9, -1.5, 1.0, 220, 30, 40, 0, 0},
        { 0.9, -0.9,  0.5, 1.0,  40, 200, 60, 0, 0},
        { 0.0,  0.9,  0.5, 1.0,  40, 60, 220, 0, 0},
    };
    ClipPoly poly = clipTriangleDouble(orig[0], orig[1], orig[2]);
    TASK_CHECK(poly.p.size() >= 4); // near clip turns the triangle into a quad

    CanvasFree c(W, H);
    z_buffer<16> z(W, H);
    c.clear({0, 0, 0, 255});
    TestShader sh;
    sh.textured = false;
    TestShader::vertex_attributes a = makeAttr(-0.9f, -0.9f, -1.5f, 1.f, {220, 30, 40});
    TestShader::vertex_attributes b = makeAttr( 0.9f, -0.9f,  0.5f, 1.f, {40, 200, 60});
    TestShader::vertex_attributes d = makeAttr( 0.0f,  0.9f,  0.5f, 1.f, {40, 60, 220});
    c.drawTriangle<Normal, None<>, false, true, true>(
        sh, W, H, a, b, d, 255, face_culling::none, &z);
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), W, H);
    int colored = countNonBlack(img);
    std::printf("windows near-clip fan polyVerts=%zu calls=%llu colored=%d\n",
                poly.p.size(), (unsigned long long)sh.calls, colored);
    TASK_CHECK(sh.calls > 50000);
    TASK_CHECK(uint64_t(sh.calls) == uint64_t(colored)); // no fan pixel double-shaded

    // Reference coverage + color/depth at safe samples over the clipped fan.
    // Build a DRef per fan triangle and sample the union.
    int samples = 0, colorErr = 0, zErr = 0, refCover = 0;
    std::vector<uint8_t> refMask(size_t(W) * H, 0);
    for (size_t k = 1; k + 1 < poly.p.size(); ++k) {
        std::vector<DVert> tv = {poly.p[0], poly.p[k], poly.p[k + 1]};
        DRef ref(W, H, tv, false, 65535.0); // all w=1 after this clip
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                DSample s = ref.sampleAt(x, y);
                if (s.inside) refMask[size_t(y) * W + x] = 1;
            }
    }
    for (int y = 6; y < H - 6; y += 5)
        for (int x = 6; x < W - 6; x += 5) {
            bool covered = false;
            DSample best;
            for (size_t k = 1; k + 1 < poly.p.size(); ++k) {
                std::vector<DVert> tv = {poly.p[0], poly.p[k], poly.p[k + 1]};
                DRef ref(W, H, tv, false, 65535.0);
                DSample s = ref.sampleAt(x, y);
                if (s.inside && s.l0 >= 0.1 && s.l1 >= 0.1 && s.l2 >= 0.1) {
                    covered = true; best = s; break;
                }
            }
            if (!covered) continue;
            const RGB &p = img[size_t(y) * W + x];
            colorErr = std::max(colorErr, std::max({std::abs(int(p.r) - int(std::lround(best.cr))),
                                                    std::abs(int(p.g) - int(std::lround(best.cg))),
                                                    std::abs(int(p.b) - int(std::lround(best.cb)))}));
            zErr = std::max(zErr, std::abs(int(z(x, y)) - int(std::lround(best.zcode))));
            ++samples;
        }
    for (uint8_t m : refMask) refCover += m;
    int prodCover = colored;
    double coverDiff = std::abs(double(prodCover) - double(refCover)) / double(refCover);
    std::printf("windows near-clip refSamples=%d colorErr=%d zErr=%d coverProd=%d ref=%d diff=%.4f\n",
                samples, colorErr, zErr, prodCover, refCover, coverDiff);
    TASK_CHECK(samples >= 100);
    TASK_CHECK(colorErr <= 2);
    TASK_CHECK(zErr <= 3);
    TASK_CHECK(coverDiff < 0.02);

    // Windowed rendering of the same clipped scene must be sample-identical.
    std::vector<Tile> tiles = makeTiles640x480();
    int rgbMis = 0, zMis = 0, tileCalls = 0;
    std::vector<RGB> stitchRgb(size_t(W) * H);
    std::vector<uint32_t> stitchZ(size_t(W) * H, 0xffffffffu);
    for (const Tile &t : tiles) {
        CanvasFree tc(t.tw, t.th);
        z_buffer<16> tz(t.tw, t.th);
        tc.clear({0, 0, 0, 255});
        tc.updateCanvasWindow(t.ox, t.oy, t.tw, t.th);
        tc.updateClipRect(t.ox, t.oy, t.ox + t.tw, t.oy + t.th);
        TestShader tsh;
        tsh.textured = false;
        TestShader::vertex_attributes ta = makeAttr(-0.9f, -0.9f, -1.5f, 1.f, {220, 30, 40});
        TestShader::vertex_attributes tb = makeAttr( 0.9f, -0.9f,  0.5f, 1.f, {40, 200, 60});
        TestShader::vertex_attributes td = makeAttr( 0.0f,  0.9f,  0.5f, 1.f, {40, 60, 220});
        tc.drawTriangle<Normal, None<>, false, true, true>(
            tsh, W, H, ta, tb, td, 255, face_culling::none, &tz);
        tileCalls += int(tsh.calls);
        for (int ly = 0; ly < t.th; ++ly)
            for (int lx = 0; lx < t.tw; ++lx) {
                color_t p{};
                tc.bitmapCanvas().decode(lx, ly, p);
                int gx = t.ox + lx, gy = t.oy + ly;
                stitchRgb[size_t(gy) * W + gx] = RGB{p.r, p.g, p.b};
                stitchZ[size_t(gy) * W + gx] = uint32_t(tz(lx, ly));
            }
    }
    for (int i = 0; i < W * H; ++i) {
        if (img[i].r != stitchRgb[i].r || img[i].g != stitchRgb[i].g || img[i].b != stitchRgb[i].b) ++rgbMis;
        // z_buffer::operator()(x, y) takes column first; i = y*W + x.
        if (z(i % W, i / W) != stitchZ[i]) ++zMis;
    }
    std::printf("windows near-clip tile seam mismatches rgb=%d z=%d calls full=%llu tiles=%d\n",
                rgbMis, zMis, (unsigned long long)sh.calls, tileCalls);
    TASK_CHECK(rgbMis == 0);
    TASK_CHECK(zMis == 0);
    TASK_CHECK(uint64_t(tileCalls) == sh.calls);
    return 0;
}

static int case_windows_small_integer_scene() {
    // Exact replay of task_support/baseline.cpp: integer-ish small scene that
    // never triggered the range bug must keep its original byte output.
    CanvasFree c(32, 32);
    z_buffer<16> z(32, 32);
    c.clear({0, 0, 0, 255});
    FlatShader s;
    s.matrix.identity();
    auto draw = [&](float depth, color_t color) {
        s.color = color;
        FlatShader::vertex_attributes a{}, b{}, d{};
        a.point = vertex3<float>{-0.75f, -0.75f, depth};
        b.point = vertex3<float>{ 0.75f, -0.75f, depth};
        d.point = vertex3<float>{ 0.0f,  0.75f, depth};
        c.drawTriangle<Normal, None<>, false, true, true>(
            s, 32, 32, a, b, d, 255, face_culling::none, &z);
    };
    draw(0.5f, {0, 200, 0, 255});
    draw(-0.5f, {180, 20, 40, 255});
    draw(0.75f, {0, 0, 250, 255});
    color_t center{};
    c.bitmapCanvas().decode(16 * 32 + 16, center);
    TASK_CHECK(center.r == 180 && center.g == 20 && center.b == 40);
    TASK_CHECK(z(16, 16) > 16000 && z(16, 16) < 17000);
    TASK_CHECK(z(16, 16) == 16383);
    color_t corner{};
    c.bitmapCanvas().decode(0, corner);
    TASK_CHECK(corner.r == 0 && corner.g == 0 && corner.b == 0);
    int covered = 0;
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), 32, 32);
    for (const RGB &p : img) if (p.r == 180) ++covered;
    TASK_CHECK(covered == 288);
    std::printf("windows small integer scene preserved covered=%d depth=%u\n",
                covered, uint32_t(z(16, 16)));
    return 0;
}

static int case_windows_64bit_control() {
    const int W = 640, H = 480;
    Bmp texBmp = makeCheckerTexture(64, 64, 4, 4);
    sampling::texture<Bmp> tex(&texBmp);
    Canvas64 c(W, H);
    z_buffer<16> z(W, H);
    c.clear({0, 0, 0, 255});
    TestShader sh;
    sh.textured = true;
    sh.tex = &tex;
    TestShader::vertex_attributes a = winAttrA();
    TestShader::vertex_attributes b = winAttrB();
    TestShader::vertex_attributes d = winAttrD();
    c.drawTriangle<Normal, None<>, false, true, true>(
        sh, W, H, a, b, d, 255, face_culling::none, &z);
    TASK_CHECK(sh.calls > 100000);
    std::vector<DVert> dv = {
        {-0.45, -0.45, 0.30, 0.50, 220, 30, 40, 0.10, 0.15},
        { 0.90, -0.90, 0.50, 1.00,  40, 200, 60, 0.90, 0.15},
        { 0.00,  1.80, 1.00, 2.00,  40, 60, 220, 0.50, 0.95},
    };
    DRef ref(W, H, dv, true, 65535.0);
    int samples = 0, checkerOk = 0, zErr = 0;
    std::vector<RGB> img = readRgb(c.bitmapCanvas(), W, H);
    for (int y = 8; y < H - 8; y += 6)
        for (int x = 8; x < W - 8; x += 6) {
            DSample s = ref.sampleAt(x, y);
            if (!s.inside || s.l0 < 0.12 || s.l1 < 0.12 || s.l2 < 0.12) continue;
            zErr = std::max(zErr, std::abs(int(z(x, y)) - int(std::lround(s.zcode))));
            auto frac = [](double t) { double f = t - std::floor(t); return std::min(f, 1.0 - f); };
            if (frac(s.uvx * 4.0) < 0.08 || frac(s.uvy * 4.0) < 0.08) continue;
            RGB expect = expectedChecker(texBmp, s.uvx, s.uvy, false);
            const RGB &p = img[size_t(y) * W + x];
            if (p.r == expect.r && p.g == expect.g && p.b == expect.b) ++checkerOk;
            ++samples;
        }
    std::printf("windows 64-bit control checkerOk=%d/%d zErr=%d\n", checkerOk, samples, zErr);
    TASK_CHECK(samples >= 100);
    TASK_CHECK(checkerOk == samples);
    TASK_CHECK(zErr <= 3);
    return 0;
}

} // namespace

/* Registration consumed by task_support/driver.c. */
const struct task_case task_cases[] = {
    {"ranges", "matrix_32_two_options_z8_z16", case_ranges_matrix_32},
    {"ranges", "matrix_640_two_options_z8_z16_ubsan", case_ranges_matrix_640},
    {"ranges", "matrix_1024_two_options_z8_z16_ubsan", case_ranges_matrix_1024},
    {"ranges", "sixtyfour_bit_1024_control", case_ranges_64bit_control},

    {"perspective", "varied_w_nonconstant_color_tilted_depth_z8_z16_vs_double", case_persp_w_color_depth},
    {"perspective", "front_back_occlusion_draw_order", case_persp_occlusion},
    {"perspective", "shipped_color_shader_q12_vs_float_vs_double", case_persp_color_q12},
    {"perspective", "shipped_sampler_shader_q12_memory_checker_vs_float", case_persp_sampler_q12_checker},

    {"windows", "offset_unequal_tiles_exact_match_and_reference", case_windows_tiles_exact},
    {"windows", "depth_off_null_callback_count", case_windows_callback_depth_off},
    {"windows", "shared_edge_quad_top_left_once", case_windows_shared_edge_quad},
    {"windows", "both_windings_and_original_culling", case_windows_winding_culling},
    {"windows", "near_clip_fan_coverage_seams_and_tiles", case_windows_near_clip_fan},
    {"windows", "small_integer_scene_original_bytes", case_windows_small_integer_scene},
    {"windows", "sixtyfour_bit_path_control", case_windows_64bit_control},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
