//=====================================================================
//
// subsurface_target.cpp - 屏幕空间次表面散射的任务测试
//
// 三组用例：capture（真实 DrawPrimitive 捕获）、lobes（独立二维离散求和
// 对照两瓣核）、geometry（donor 回填与扩散宽度）。不定义 main，由
// task_support/driver.c 驱动。
//
//=====================================================================
#include "task_support/check.h"

#include "subsurface.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>


namespace {


//---------------------------------------------------------------------
// 通用工具
//---------------------------------------------------------------------
static bool closeFloat(float a, float e) {
    const float d = std::fabs(a - e);
    return d <= 3e-5f + 3e-5f * std::fabs(e);
}

static bool closeVec(const Vec3f& a, const Vec3f& e) {
    return closeFloat(a.x, e.x) && closeFloat(a.y, e.y) &&
           closeFloat(a.z, e.z);
}

static bool finiteVec(const Vec3f& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

static sss::Surface makeSurface(const Vec3f& pos, const Vec3f& normal,
                                const Vec3f& irr, const Vec3f& alb,
                                const Vec3f& spec, uint32_t obj,
                                uint32_t prof) {
    sss::Surface s;
    s.keep = true;
    s.position = pos;
    s.normal = normal;
    s.irradiance = irr;
    s.albedo = alb;
    s.specular = spec;
    s.object_id = obj;
    s.profile_id = prof;
    return s;
}

// 填满 width*height 的手工帧：同一 object/profile、恒定深度与法线
static sss::Frame makeFullFrame(int width, int height, const Vec3f& bg,
                                 float z, uint32_t obj, uint32_t prof) {
    sss::Frame f;
    f.width = width;
    f.height = height;
    f.background = bg;
    f.pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            f.at(x, y) = makeSurface(Vec3f(static_cast<float>(x),
                                           static_cast<float>(y), z),
                                     Vec3f(0, 0, 1),
                                     Vec3f(0, 0, 0), Vec3f(1, 1, 1),
                                     Vec3f(0, 0, 0), obj, prof);
        }
    }
    return f;
}


//---------------------------------------------------------------------
// 独立的直接二维离散求和参考实现（13x13 个采样，逐角 donor 判断，
// 无效 donor 回退中心照度）。仅用于所有 donor 几何有效的场景，
// 与生产代码的水平/垂直两遍实现相互独立。
//---------------------------------------------------------------------
struct RefCache {
    std::vector<Vec3f> unit;
    std::vector<char> valid;
};

static RefCache buildNormals(const sss::Frame& f) {
    RefCache c;
    const size_t n = f.pixels.size();
    c.unit.resize(n);
    c.valid.assign(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (!f.pixels[i].keep) continue;
        const Vec3f& nm = f.pixels[i].normal;
        if (!finiteVec(nm)) continue;
        const float len = vector_length(nm);
        if (!(len > 0.0f)) continue;
        c.unit[i] = nm / len;
        c.valid[i] = 1;
    }
    return c;
}

static bool refDonorValid(const sss::Frame& f, const RefCache& c,
                          size_t center, int x, int y,
                          const sss::Options& opt) {
    if (x < 0 || x >= f.width || y < 0 || y >= f.height) return false;
    const size_t di = static_cast<size_t>(y) * f.width + x;
    const sss::Surface& s = f.pixels[di];
    const sss::Surface& ce = f.pixels[center];
    if (!s.keep) return false;
    if (s.object_id != ce.object_id || s.profile_id != ce.profile_id)
        return false;
    if (!finiteVec(s.position) || !finiteVec(ce.position) ||
        !finiteVec(s.irradiance) || !finiteVec(s.albedo) ||
        !finiteVec(s.specular))
        return false;
    if (std::fabs(s.position.z - ce.position.z) > opt.depth_limit)
        return false;
    if (!c.valid[di] || !c.valid[center]) return false;
    return vector_dot(c.unit[di], c.unit[center]) >= opt.normal_min_cos;
}

static float refBilinear(const sss::Frame& f, const RefCache& c,
                         size_t center, float fx, float fy, int channel,
                         const std::vector<Vec3f>& source, float centerValue,
                         const sss::Options& opt) {
    const int x0 = static_cast<int>(std::floorf(fx));
    const int y0 = static_cast<int>(std::floorf(fy));
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const int x1 = x0 + 1, y1 = y0 + 1;
    const float w[4] = { (1 - tx) * (1 - ty), tx * (1 - ty),
                         (1 - tx) * ty, tx * ty };
    const int cx[4] = { x0, x1, x0, x1 };
    const int cy[4] = { y0, y0, y1, y1 };
    float acc = 0.0f;
    for (int q = 0; q < 4; ++q) {
        if (refDonorValid(f, c, center, cx[q], cy[q], opt)) {
            acc += w[q] *
                   source[static_cast<size_t>(cy[q]) * f.width + cx[q]]
                             [channel];
        } else {
            acc += w[q] * centerValue;
        }
    }
    return acc;
}

static std::vector<Vec3f> referenceResolve(
        const sss::Frame& f, const std::vector<sss::Profile>& profiles,
        const sss::Options& opt) {
    const size_t N = f.pixels.size();
    const RefCache cache = buildNormals(f);
    std::vector<Vec3f> source(N, Vec3f(0, 0, 0));
    for (size_t i = 0; i < N; ++i)
        if (f.pixels[i].keep) source[i] = f.pixels[i].irradiance;

    float t[13], gw[13], sum = 0.0f;
    for (int k = -6; k <= 6; ++k) {
        t[k + 6] = k * 0.5f;
        gw[k + 6] = std::exp(-t[k + 6] * t[k + 6] * 0.5f);
        sum += gw[k + 6];
    }

    std::vector<Vec3f> out(N);
    for (int y = 0; y < f.height; ++y) {
        for (int x = 0; x < f.width; ++x) {
            const size_t i = static_cast<size_t>(y) * f.width + x;
            const sss::Surface& p = f.pixels[i];
            if (!p.keep) { out[i] = f.background; continue; }
            if (p.profile_id == UINT32_MAX) {
                out[i] = p.albedo * p.irradiance + p.specular;
                continue;
            }
            Vec3f diffuse(0, 0, 0);
            for (const sss::Lobe& lobe : profiles[p.profile_id].lobes) {
                for (int ch = 0; ch < 3; ++ch) {
                    const float cval = p.irradiance[ch];
                    const float sigma = lobe.sigma[ch];
                    if (sigma == 0.0f ||
                        !std::isfinite(p.position.z) || p.position.z <= 0) {
                        diffuse[ch] += lobe.weight[ch] * cval;
                        continue;
                    }
                    const float rx = sigma * opt.focal_x / p.position.z;
                    const float ry = sigma * opt.focal_y / p.position.z;
                    float acc = 0.0f;
                    for (int kx = 0; kx < 13; ++kx) {
                        for (int ky = 0; ky < 13; ++ky) {
                            const float fx = x + t[kx] * rx;
                            const float fy = y + t[ky] * ry;
                            acc += gw[kx] * gw[ky] *
                                   refBilinear(f, cache, i, fx, fy, ch,
                                               source, cval, opt);
                        }
                    }
                    diffuse[ch] += lobe.weight[ch] * acc / (sum * sum);
                }
            }
            out[i] = p.albedo * diffuse + p.specular;
        }
    }
    return out;
}


//---------------------------------------------------------------------
// 捕获装置：真实 VertexShader + 真实 SubsurfaceShader + DrawPrimitive
//---------------------------------------------------------------------
struct TriVertex {
    Vec4f clip;
    Vec3f vpos;
    Vec3f normal;
    Vec3f irr;
    Vec3f alb;
    Vec3f spec;
    uint32_t obj;
    uint32_t prof;
};

struct Probe : SubsurfaceRenderHelp {
    using SubsurfaceRenderHelp::SubsurfaceRenderHelp;
    uint32_t pixel(int x, int y) const {
        return _frame_buffer->GetPixel(x, y);
    }
    float depth(int x, int y) const { return _depth_buffer[y][x]; }
};

struct CaptureRig {
    Probe& dev;
    TriVertex v[3];
    bool forceKeepFalse = false;
    int vsCalls = 0;     // 本次 draw 的 VS 调用次数
    int sssCalls = 0;    // 本次 draw 的次表面回调次数

    static constexpr int K_POS = 1, K_NRM = 2, K_IRR = 3, K_ALB = 4,
                         K_SPC = 5, K_OBJ = 6, K_PROF = 7;

    explicit CaptureRig(Probe& d) : dev(d) {}

    void draw() {
        vsCalls = 0;
        sssCalls = 0;
        dev.SetVertexShader([&](int index, ShaderContext& out) -> Vec4f {
            ++vsCalls;
            const TriVertex& tv = v[index];
            out.varying_vec3f[K_POS] = tv.vpos;
            out.varying_vec3f[K_NRM] = tv.normal;
            out.varying_vec3f[K_IRR] = tv.irr;
            out.varying_vec3f[K_ALB] = tv.alb;
            out.varying_vec3f[K_SPC] = tv.spec;
            out.varying_float[K_OBJ] = static_cast<float>(tv.obj);
            out.varying_float[K_PROF] = static_cast<float>(tv.prof);
            return tv.clip;
        });
        dev.SetSubsurfaceShader(
            [&](const ShaderContext& in) -> sss::Surface {
                ++sssCalls;
                sss::Surface s;
                s.keep = !forceKeepFalse;
                s.position = in.varying_vec3f.at(K_POS);
                s.normal = in.varying_vec3f.at(K_NRM);
                s.irradiance = in.varying_vec3f.at(K_IRR);
                s.albedo = in.varying_vec3f.at(K_ALB);
                s.specular = in.varying_vec3f.at(K_SPC);
                s.object_id =
                    static_cast<uint32_t>(in.varying_float.at(K_OBJ));
                s.profile_id =
                    static_cast<uint32_t>(in.varying_float.at(K_PROF));
                return s;
            });
        dev.DrawPrimitive();
    }
};

// 与 baseline 相同的屏幕三角形 NDC 顶点，覆盖像素 (16,12)
static const float TRI_XY[3][2] = {
    { -.75f, -.75f }, { .75f, -.75f }, { 0.f, .75f }
};

static TriVertex makeTriVertex(int idx, float w, uint32_t obj,
                               uint32_t prof, const Vec3f& vpos,
                               const Vec3f& normal, const Vec3f& irr,
                               const Vec3f& alb, const Vec3f& spec) {
    TriVertex tv;
    tv.clip = Vec4f(TRI_XY[idx][0] * w, TRI_XY[idx][1] * w, 0.5f * w, w);
    tv.vpos = vpos;
    tv.normal = normal;
    tv.irr = irr;
    tv.alb = alb;
    tv.spec = spec;
    tv.obj = obj;
    tv.prof = prof;
    return tv;
}

static const Vec3f NRM_Z(0, 0, 1);
static const Vec3f ONE(1, 1, 1);


//=====================================================================
// capture 组
//=====================================================================

// 不等 w 的透视属性：插值结果必须透视正确，法线被归一化
static int cap_perspective() {
    Probe dev(32, 24);
    const float w[3] = { 1.0f, 2.0f, 4.0f };
    const float vals[3] = { 2.0f, 5.0f, 9.0f };
    CaptureRig rig(dev);
    for (int i = 0; i < 3; ++i) {
        rig.v[i] = makeTriVertex(
            i, w[i], 7, 0,
            Vec3f(vals[i], 0.5f * i, 4.0f + 0.1f * i), NRM_Z,
            Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    }
    dev.BeginSubsurface(Vec3f(0.01f, 0.02f, 0.03f));
    rig.draw();
    sss::Frame frame = dev.EndSubsurface();

    // 与 baseline 完全相同的重心坐标与透视公式
    const float a = 35.0f / 144.0f, b = 41.0f / 144.0f, c = 17.0f / 36.0f;
    const float reciprocal = a + b / 2.0f + c / 4.0f;
    const float expected =
        (a * vals[0] + b * vals[1] / 2.0f + c * vals[2] / 4.0f) / reciprocal;

    const sss::Surface& p = frame.at(16, 12);
    TASK_CHECK(p.keep);
    TASK_CHECK(closeFloat(p.position.x, expected));
    TASK_CHECK(p.position.z > 0.0f && std::isfinite(p.position.z));
    TASK_CHECK(closeFloat(vector_length(p.normal), 1.0f));
    TASK_CHECK(frame.at(0, 0).keep == false);
    TASK_CHECK(closeVec(frame.background, Vec3f(0.01f, 0.02f, 0.03f)));
    return 0;
}

// HDR 保留与真实遮挡（近者获胜）
static int cap_hdr_occlusion() {
    Probe dev(32, 24);
    dev.BeginSubsurface(Vec3f(0, 0, 0));

    CaptureRig far(dev);
    for (int i = 0; i < 3; ++i)
        far.v[i] = makeTriVertex(i, 8.0f, 100, 0,
                                 Vec3f(i, i, 8.0f), NRM_Z,
                                 Vec3f(0.2f, 0.2f, 0.2f), ONE,
                                 Vec3f(0, 0, 0));
    far.draw();

    CaptureRig near_(dev);
    for (int i = 0; i < 3; ++i)
        near_.v[i] = makeTriVertex(i, 0.5f, 200, 0,
                                   Vec3f(i, i, 2.0f), NRM_Z,
                                   Vec3f(3.0f, 4.0f, 5.0f),   // HDR 照度
                                   Vec3f(2.0f, 2.0f, 2.0f),   // HDR 反照率
                                   Vec3f(10.0f, 0.0f, 0.0f)); // HDR 高光
    near_.draw();

    sss::Frame frame = dev.EndSubsurface();
    const sss::Surface& p = frame.at(16, 12);
    TASK_CHECK(p.keep);
    TASK_CHECK(p.object_id == 200);
    TASK_CHECK(closeVec(p.irradiance, Vec3f(3, 4, 5)));
    TASK_CHECK(closeVec(p.albedo, Vec3f(2, 2, 2)));
    TASK_CHECK(closeVec(p.specular, Vec3f(10, 0, 0)));
    TASK_CHECK(p.position.z > 0.0f && p.position.z < 8.0f);
    return 0;
}

// keep=false 不占深度、不覆盖已有表面
static int cap_keep_false() {
    Probe dev(32, 24);
    dev.BeginSubsurface(Vec3f(0, 0, 0));

    CaptureRig a(dev);   // rhw = 1
    for (int i = 0; i < 3; ++i)
        a.v[i] = makeTriVertex(i, 1.0f, 11, 0, Vec3f(0, 0, 3), NRM_Z,
                               Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    a.draw();

    CaptureRig skipped(dev);  // rhw = 4，本来最近，但 keep=false
    skipped.forceKeepFalse = true;
    for (int i = 0; i < 3; ++i)
        skipped.v[i] = makeTriVertex(i, 0.25f, 99, 0, Vec3f(0, 0, 1),
                                     NRM_Z, Vec3f(9, 9, 9), ONE,
                                     Vec3f(0, 0, 0));
    skipped.draw();

    // 若 keep=false 偷写了深度，这个 rhw=2 的面会被挡掉
    CaptureRig c(dev);
    for (int i = 0; i < 3; ++i)
        c.v[i] = makeTriVertex(i, 0.5f, 22, 0, Vec3f(0, 0, 2), NRM_Z,
                               Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    c.draw();

    sss::Frame frame = dev.EndSubsurface();
    const sss::Surface& p = frame.at(16, 12);
    TASK_CHECK(p.keep);
    TASK_CHECK(p.object_id == 22);
    TASK_CHECK(closeVec(p.irradiance, Vec3f(1, 1, 1)));
    return 0;
}

// 普通帧隔离与快照独立性
static int cap_isolation_snapshot() {
    Probe dev(32, 24);
    dev.SetBGColor(0xff101010);
    dev.Clear();
    dev.SetPixel(16, 12, 0xffaabbcc);
    const uint32_t markerColor = dev.pixel(16, 12);
    const float markerDepth = dev.depth(16, 12);

    dev.BeginSubsurface(Vec3f(0, 0, 0));
    CaptureRig rig(dev);
    for (int i = 0; i < 3; ++i)
        rig.v[i] = makeTriVertex(i, 1.0f, 5, 0, Vec3f(0, 0, 3), NRM_Z,
                                 Vec3f(1, 2, 3), ONE, Vec3f(4, 5, 6));
    rig.draw();
    sss::Frame frame = dev.EndSubsurface();

    // 捕获不触碰普通颜色/深度附件
    TASK_CHECK(dev.pixel(16, 12) == markerColor);
    TASK_CHECK(dev.depth(16, 12) == markerDepth);

    const Vec3f savedIrr = frame.at(16, 12).irradiance;
    const Vec3f savedSpec = frame.at(16, 12).specular;

    // 结束后替换回调、Reset、另一台设备绘制，旧帧不变
    dev.SetSubsurfaceShader(nullptr);
    dev.Reset();

    Probe other(32, 24);
    other.BeginSubsurface(Vec3f(0, 0, 0));
    CaptureRig rig2(other);
    for (int i = 0; i < 3; ++i)
        rig2.v[i] = makeTriVertex(i, 1.0f, 77, 0, Vec3f(0, 0, 9), NRM_Z,
                                  Vec3f(0.1f, 0.1f, 0.1f), ONE,
                                  Vec3f(0, 0, 0));
    rig2.draw();
    sss::Frame otherFrame = other.EndSubsurface();

    TASK_CHECK(frame.width == 32 && frame.height == 24);
    TASK_CHECK(frame.pixels.size() ==
               static_cast<size_t>(32) * 24);
    TASK_CHECK(closeVec(frame.at(16, 12).irradiance, savedIrr));
    TASK_CHECK(closeVec(frame.at(16, 12).specular, savedSpec));
    TASK_CHECK(frame.at(16, 12).object_id == 5);
    TASK_CHECK(otherFrame.at(16, 12).object_id == 77);
    return 0;
}

// 每个角 VS 只调用一次；深度失败不调用次表面回调；相等深度仍覆盖
static int cap_call_discipline() {
    Probe dev(32, 24);
    dev.BeginSubsurface(Vec3f(0, 0, 0));

    CaptureRig near_(dev);   // rhw = 2
    for (int i = 0; i < 3; ++i)
        near_.v[i] = makeTriVertex(i, 0.5f, 1, 0, Vec3f(0, 0, 2), NRM_Z,
                                   Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    near_.draw();
    TASK_CHECK(near_.vsCalls == 3);          // 三个角各一次
    TASK_CHECK(near_.sssCalls > 50);
    const int covered = near_.sssCalls;

    CaptureRig far(dev);                     // rhw = 0.125，全部被挡
    for (int i = 0; i < 3; ++i)
        far.v[i] = makeTriVertex(i, 8.0f, 2, 0, Vec3f(0, 0, 8), NRM_Z,
                                 Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    far.draw();
    TASK_CHECK(far.vsCalls == 3);            // VS 仍然每角一次
    TASK_CHECK(far.sssCalls == 0);           // 深度失败不调新回调

    CaptureRig equal(dev);                   // 相等 rhw=2，后提交覆盖
    for (int i = 0; i < 3; ++i)
        equal.v[i] = makeTriVertex(i, 0.5f, 3, 0, Vec3f(0, 0, 2), NRM_Z,
                                   Vec3f(1, 1, 1), ONE, Vec3f(0, 0, 0));
    equal.draw();
    TASK_CHECK(equal.sssCalls == covered);   // 相等深度逐像素回调并覆盖

    sss::Frame frame = dev.EndSubsurface();
    TASK_CHECK(frame.at(16, 12).object_id == 3);
    return 0;
}

// 普通 PixelShader 路径行为不变 + 生命周期异常
static int cap_normal_path_and_lifecycle() {
    Probe dev(32, 24);
    dev.SetBGColor(0xff000000);
    dev.Clear();

    // 非捕获期间走原 PS 路径
    int psCalls = 0;
    dev.SetVertexShader([&](int i, ShaderContext& out) -> Vec4f {
        out.varying_float[0] = static_cast<float>(i);
        return Vec4f(TRI_XY[i][0], TRI_XY[i][1], 0.5f, 1.0f);
    });
    dev.SetPixelShader([&](ShaderContext&) -> Vec4f {
        ++psCalls;
        return Vec4f(0.1f, 0.2f, 0.3f, 1.0f);
    });
    TASK_CHECK(dev.DrawPrimitive());
    TASK_CHECK(psCalls > 50);
    TASK_CHECK(dev.pixel(16, 12) ==
               vector_to_color(Vec4f(0.1f, 0.2f, 0.3f, 1.0f)));
    TASK_CHECK(dev.depth(16, 12) > 0.0f);

    auto throwsLogic = [](const std::function<void()>& fn) -> bool {
        try { fn(); }
        catch (const std::logic_error&) { return true; }
        catch (...) { return false; }
        return false;
    };

    Probe d2(16, 16);
    TASK_CHECK(throwsLogic([&] { d2.EndSubsurface(); }));
    d2.BeginSubsurface(Vec3f(0, 0, 0));
    TASK_CHECK(throwsLogic([&] { d2.BeginSubsurface(Vec3f(0, 0, 0)); }));
    d2.Clear();
    TASK_CHECK(throwsLogic([&] { d2.EndSubsurface(); }));

    Probe d3(16, 16);
    d3.BeginSubsurface(Vec3f(0, 0, 0));
    d3.Init(8, 8);
    TASK_CHECK(throwsLogic([&] { d3.EndSubsurface(); }));

    Probe d4(16, 16);
    d4.BeginSubsurface(Vec3f(0, 0, 0));
    d4.Reset();
    TASK_CHECK(throwsLogic([&] { d4.EndSubsurface(); }));
    return 0;
}


//=====================================================================
// lobes 组
//---------------------------------------------------------------------
// 内部区域判定：保证 13 个 tap 的双线性采样都落在图内
static bool interior(int x, int y, int w, int h, float maxRadius) {
    const float reach = 3.0f * maxRadius + 1.0f;
    return x >= reach && x <= w - 1 - reach &&
           y >= reach && y <= h - 1 - reach;
}

// 两瓣异宽 RGB 脉冲，对照直接二维离散求和
static int lobe_two_lobe_pulse() {
    const int W = 21, H = 21;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0.05f, 0.07f, 0.09f),
                                 5.0f, 0, 0);
    f.at(W / 2, H / 2).irradiance = Vec3f(1.0f, 2.0f, 3.0f);  // HDR 脉冲

    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.30f, 0.20f, 0.10f), Vec3f(0.6f, 0.5f, 0.4f) });
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.80f, 0.60f, 0.40f), Vec3f(0.4f, 0.5f, 0.6f) });
    const sss::Options opt{ 10.0f, 10.0f, 100.0f, -1.0f };

    std::vector<sss::Profile> profiles = { prof };
    std::vector<Vec3f> got = sss::resolve(f, profiles, opt);
    std::vector<Vec3f> ref = referenceResolve(f, profiles, opt);

    float maxR = 0.0f;
    for (const sss::Lobe& l : prof.lobes)
        for (int ch = 0; ch < 3; ++ch)
            maxR = std::max(maxR, l.sigma[ch] * opt.focal_x / 5.0f);

    unsigned checked = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            if (!interior(x, y, W, H, maxR)) continue;
            TASK_CHECK(closeVec(got[static_cast<size_t>(y) * W + x],
                                ref[static_cast<size_t>(y) * W + x]));
            ++checked;
        }
    }
    TASK_CHECK(checked >= 50);

    // 底色与镜面合成：中心 albedo*(扩散照度)+spec
    sss::Surface& center = f.at(W / 2, H / 2);
    center.albedo = Vec3f(0.9f, 0.7f, 0.6f);
    center.specular = Vec3f(7.0f, 7.0f, 7.0f);
    std::vector<Vec3f> got2 = sss::resolve(f, profiles, opt);
    const Vec3f diffOnly = got[static_cast<size_t>(H / 2) * W + W / 2];
    const Vec3f expectCompose =
        center.albedo *
            (diffOnly - Vec3f(0, 0, 0)) +   // 之前 spec 为 0
        center.specular;
    TASK_CHECK(closeVec(
        got2[static_cast<size_t>(H / 2) * W + W / 2], expectCompose));
    return 0;
}

// 明确的混合核交叉项反例：先混合水平结果再统一纵向模糊是错的
static int lobe_cross_term_counterexample() {
    const int W = 27, H = 27;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 4.0f, 0, 0);
    f.at(W / 2, H / 2).irradiance = Vec3f(1, 1, 1);

    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.10f, 0.10f, 0.10f), Vec3f(0.5f, 0.5f, 0.5f) });
    prof.lobes.push_back(sss::Lobe{
        Vec3f(1.20f, 1.20f, 1.20f), Vec3f(0.5f, 0.5f, 0.5f) });
    sss::Options opt{ 8.0f, 8.0f, 100.0f, -1.0f };
    std::vector<sss::Profile> profiles = { prof };

    const std::vector<Vec3f> correct = sss::resolve(f, profiles, opt);
    const std::vector<Vec3f> ref = referenceResolve(f, profiles, opt);

    // 错误做法：两瓣水平结果先混合，再用单一（窄瓣）纵向核统一模糊
    const size_t N = f.pixels.size();
    std::vector<Vec3f> horizon(N, Vec3f(0, 0, 0));
    float t[13], gw[13], wsum = 0;
    for (int k = -6; k <= 6; ++k) {
        t[k + 6] = k * 0.5f;
        gw[k + 6] = std::exp(-t[k + 6] * t[k + 6] * 0.5f);
        wsum += gw[k + 6];
    }
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const size_t i = static_cast<size_t>(y) * W + x;
            const sss::Surface& p = f.pixels[i];
            for (int ch = 0; ch < 3; ++ch) {
                float mix = 0.0f;
                for (const sss::Lobe& lobe : prof.lobes) {
                    const float r = lobe.sigma[ch] * opt.focal_x /
                                    p.position.z;
                    float acc = 0.0f;
                    for (int q = 0; q < 13; ++q) {
                        float fx = x + t[q] * r;
                        int x0 = (int)std::floorf(fx);
                        float tx = fx - x0;
                        float v0 = (x0 >= 0 && x0 < W)
                                       ? f.at(x0, y).irradiance[ch]
                                       : p.irradiance[ch];
                        float v1 = (x0 + 1 >= 0 && x0 + 1 < W)
                                       ? f.at(x0 + 1, y).irradiance[ch]
                                       : p.irradiance[ch];
                        acc += gw[q] * ((1 - tx) * v0 + tx * v1);
                    }
                    mix += lobe.weight[ch] * (acc / wsum);
                }
                horizon[i][ch] = mix;
            }
        }
    }
    const float narrowR = prof.lobes[0].sigma[0] * opt.focal_y / 4.0f;
    std::vector<Vec3f> wrong(N, Vec3f(0, 0, 0));
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const size_t i = static_cast<size_t>(y) * W + x;
            for (int ch = 0; ch < 3; ++ch) {
                float acc = 0.0f;
                for (int q = 0; q < 13; ++q) {
                    float fy = y + t[q] * narrowR;
                    int y0 = (int)std::floorf(fy);
                    float ty = fy - y0;
                    Vec3f v0 = (y0 >= 0 && y0 < H) ? horizon[y0 * W + x]
                                                   : horizon[i];
                    Vec3f v1 = (y0 + 1 >= 0 && y0 + 1 < H)
                                   ? horizon[(y0 + 1) * W + x]
                                   : horizon[i];
                    acc += gw[q] * ((1 - ty) * v0[ch] + ty * v1[ch]);
                }
                wrong[i][ch] = acc / wsum;
            }
        }
    }

    // 偏离中心的像素上，错误合并与正确结果必须有可观测差异
    float maxGap = 0.0f;
    for (size_t i = 0; i < N; ++i)
        maxGap = std::max(maxGap, std::fabs(wrong[i].x - correct[i].x));
    TASK_CHECK(maxGap > 1e-3f);

    // 生产实现必须等于逐瓣独立两遍的正确结果
    float maxR = 0.0f;
    for (const sss::Lobe& l : prof.lobes)
        maxR = std::max(maxR, l.sigma[0] * opt.focal_x / 4.0f);
    unsigned checked = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            if (!interior(x, y, W, H, maxR)) continue;
            TASK_CHECK(closeVec(correct[static_cast<size_t>(y) * W + x],
                                ref[static_cast<size_t>(y) * W + x]));
            ++checked;
        }
    }
    TASK_CHECK(checked >= 50);
    return 0;
}

// 常量照度：边缘回填中心，结果处处守恒为常量
static int lobe_constant_field() {
    const int W = 13, H = 11;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 6.0f, 3, 0);
    for (auto& s : f.pixels) s.irradiance = Vec3f(0.7f, 0.8f, 0.9f);

    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.5f, 0.7f, 0.9f), Vec3f(0.3f, 0.2f, 0.6f) });
    prof.lobes.push_back(sss::Lobe{
        Vec3f(1.1f, 0.4f, 0.2f), Vec3f(0.7f, 0.8f, 0.4f) });
    const sss::Options opt{ 12.0f, 9.0f, 50.0f, -1.0f };
    std::vector<sss::Profile> profiles = { prof };

    std::vector<Vec3f> got = sss::resolve(f, profiles, opt);
    for (const Vec3f& v : got)
        TASK_CHECK(closeVec(v, Vec3f(0.7f, 0.8f, 0.9f)));
    return 0;
}

// 零 sigma 通道直通中心；1x1 帧可解析；非法参数抛异常
static int lobe_zero_sigma_and_1x1() {
    // 零 sigma：该通道无论邻居如何都等于中心照度
    const int W = 9, H = 9;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 3.0f, 0, 0);
    f.at(4, 4).irradiance = Vec3f(2.0f, 3.0f, 4.0f);
    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.0f, 0.7f, 0.0f), Vec3f(1.0f, 1.0f, 1.0f) });  // R/B 零宽
    sss::Options opt{ 10.0f, 10.0f, 100.0f, -1.0f };
    std::vector<sss::Profile> profiles = { prof };
    std::vector<Vec3f> got = sss::resolve(f, profiles, opt);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const Vec3f& v = got[static_cast<size_t>(y) * W + x];
            TASK_CHECK(closeFloat(v.x, f.at(x, y).irradiance.x));
            TASK_CHECK(closeFloat(v.z, f.at(x, y).irradiance.z));
        }
    }

    // 1x1 帧：表面像素走局部材质，空像素走背景
    sss::Frame one;
    one.width = one.height = 1;
    one.background = Vec3f(0.3f, 0.2f, 0.1f);
    one.pixels.resize(1);
    one.pixels[0] = makeSurface(Vec3f(0, 0, 2), NRM_Z,
                                Vec3f(0.5f, 0.5f, 0.5f),
                                Vec3f(0.8f, 0.6f, 0.4f),
                                Vec3f(0.2f, 0.1f, 0.0f), 1, UINT32_MAX);
    std::vector<Vec3f> r1 = sss::resolve(one, profiles, opt);
    TASK_CHECK(closeVec(r1[0],
                        Vec3f(0.8f, 0.6f, 0.4f) * Vec3f(0.5f, 0.5f, 0.5f) +
                            Vec3f(0.2f, 0.1f, 0.0f)));
    one.pixels[0].keep = false;
    std::vector<Vec3f> r2 = sss::resolve(one, profiles, opt);
    TASK_CHECK(closeVec(r2[0], one.background));

    // 参数校验
    auto invalid = [&](sss::Frame ff, std::vector<sss::Profile> pp,
                       sss::Options oo) -> bool {
        try { sss::resolve(ff, pp, oo); }
        catch (const std::invalid_argument&) { return true; }
        catch (...) { return false; }
        return false;
    };
    sss::Options bad = opt;
    bad.focal_x = 0.0f;
    TASK_CHECK(invalid(f, profiles, bad));
    bad = opt; bad.depth_limit = -1.0f;
    TASK_CHECK(invalid(f, profiles, bad));
    bad = opt; bad.normal_min_cos = 1.5f;
    TASK_CHECK(invalid(f, profiles, bad));
    std::vector<sss::Profile> emptyProfile(1);
    TASK_CHECK(invalid(f, emptyProfile, opt));            // 0 瓣
    std::vector<sss::Profile> five(1);
    for (int i = 0; i < 5; ++i)
        five[0].lobes.push_back(
            sss::Lobe{ Vec3f(0.1f, 0.1f, 0.1f),
                       Vec3f(0.2f, 0.2f, 0.2f) });
    TASK_CHECK(invalid(f, five, opt));                    // 5 瓣
    std::vector<sss::Profile> badWeight(1);
    badWeight[0].lobes.push_back(sss::Lobe{
        Vec3f(0.1f, 0.1f, 0.1f), Vec3f(0.5f, 0.5f, 0.5f) });
    TASK_CHECK(invalid(f, badWeight, opt));               // 权重和 != 1
    sss::Frame badSize = f;
    badSize.pixels.pop_back();
    TASK_CHECK(invalid(badSize, profiles, opt));          // 尺寸不符
    sss::Frame badId = f;
    badId.at(0, 0).profile_id = 99;
    TASK_CHECK(invalid(badId, profiles, opt));            // 下标越界
    return 0;
}


//=====================================================================
// geometry 组
//=====================================================================

// 斜视深度断层：跨深度差的 donor 逐份回退中心
static int geo_oblique_depth_backfill() {
    const int W = 11, H = 5;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 4.0f, 1, 0);
    // 斜视表面：深度沿 x 缓慢变化
    for (int x = 0; x < W; ++x)
        for (int y = 0; y < H; ++y)
            f.at(x, y).position = Vec3f(static_cast<float>(x),
                                        static_cast<float>(y),
                                        4.0f + 0.05f * x);
    // 左半与右半之间制造一个深度断层（x=5 与 x=6 之间）
    for (int x = 6; x < W; ++x)
        for (int y = 0; y < H; ++y)
            f.at(x, y).position.z += 5.0f;
    f.at(6, 2).irradiance = Vec3f(1, 1, 1);   // 紧贴断层右侧的亮脉冲

    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.5f, 0.5f, 0.5f), Vec3f(1, 1, 1) });
    sss::Options tight{ 10.0f, 10.0f, 0.5f, -1.0f };
    sss::Options loose{ 10.0f, 10.0f, 100.0f, -1.0f };
    std::vector<sss::Profile> profiles = { prof };

    std::vector<Vec3f> blocked = sss::resolve(f, profiles, tight);
    std::vector<Vec3f> leaked = sss::resolve(f, profiles, loose);
    const size_t receiver = static_cast<size_t>(2) * W + 5;  // 断层左侧邻接像素

    // 紧 depth_limit：断层左侧像素拿不到右侧脉冲，保持自身照度 0
    TASK_CHECK(closeVec(blocked[receiver], Vec3f(0, 0, 0)));
    // 松 depth_limit：同一像素可以收到右侧能量
    TASK_CHECK(leaked[receiver].x > 1e-4f);
    // 同一深度区域内部仍正常扩散
    TASK_CHECK(leaked[receiver].x > blocked[receiver].x);
    return 0;
}

// 分数采样 + 图边：唯一深度让所有邻接 donor 失效，逐份回退中心
static int geo_fractional_edge_backfill() {
    const int W = 7, H = 7;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0.1f, 0.1f, 0.1f), 3.0f, 0, 0);
    // 角像素使用与所有邻居不同的深度，depth_limit=0 => 邻居全部失效
    f.at(0, 0).position.z = 9.0f;
    f.at(0, 0).irradiance = Vec3f(0.42f, 0.55f, 0.67f);
    // 非整数像素半径，强制走分数双线性
    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.41f, 0.53f, 0.67f), Vec3f(1, 1, 1) });
    sss::Options opt{ 7.3f, 5.9f, 0.0f, -1.0f };
    std::vector<sss::Profile> profiles = { prof };

    std::vector<Vec3f> got = sss::resolve(f, profiles, opt);
    TASK_CHECK(closeVec(got[0], f.at(0, 0).irradiance));

    // 放宽深度限制后，角像素能收到来自邻居（照度 0）的能量而变暗
    sss::Options open = opt;
    open.depth_limit = 100.0f;
    std::vector<Vec3f> gotOpen = sss::resolve(f, profiles, open);
    TASK_CHECK(gotOpen[0].x < got[0].x);

    // 内部分数采样与独立二维参考一致：用更大的帧，保证所有 tap 都在图内
    const int GW = 21, GH = 21;
    sss::Frame g = makeFullFrame(GW, GH, Vec3f(0, 0, 0), 3.0f, 0, 0);
    g.at(10, 10).irradiance = Vec3f(1.7f, 0.6f, 2.3f);
    std::vector<Vec3f> gGot = sss::resolve(g, profiles, open);
    std::vector<Vec3f> gRef = referenceResolve(g, profiles, open);
    float maxRg = 0.0f;
    for (const sss::Lobe& l : profiles[0].lobes)
        for (int ch = 0; ch < 3; ++ch)
            maxRg = std::max(maxRg, l.sigma[ch] * open.focal_x / 3.0f);
    unsigned gchecked = 0;
    for (int y = 0; y < GH; ++y) {
        for (int x = 0; x < GW; ++x) {
            if (!interior(x, y, GW, GH, maxRg)) continue;
            TASK_CHECK(closeVec(gGot[static_cast<size_t>(y) * GW + x],
                                gRef[static_cast<size_t>(y) * GW + x]));
            ++gchecked;
        }
    }
    TASK_CHECK(gchecked >= 9);
    return 0;
}

// 不同实例/材质与法线断层阻挡捐赠；局部材质不扩散
static int geo_instance_material_normal() {
    const int W = 15, H = 7;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 4.0f, 1, 0);
    for (int x = 8; x < W; ++x)
        for (int y = 0; y < H; ++y) {
            f.at(x, y).object_id = 2;       // 不同实例
            f.at(x, y).profile_id = 1;      // 不同材质剖面
        }
    // 只在右侧物体放脉冲，单独检查边界阻挡
    f.at(11, 3).irradiance = Vec3f(1, 1, 1);

    sss::Profile p0, p1;
    p0.lobes.push_back(sss::Lobe{
        Vec3f(0.6f, 0.6f, 0.6f), Vec3f(1, 1, 1) });
    p1.lobes.push_back(sss::Lobe{
        Vec3f(0.6f, 0.6f, 0.6f), Vec3f(1, 1, 1) });
    sss::Options opt{ 10.0f, 10.0f, 100.0f, 0.0f };
    std::vector<sss::Profile> profiles = { p0, p1 };

    std::vector<Vec3f> got = sss::resolve(f, profiles, opt);
    // 能量不能跨过中间的实例/材质边界：左侧邻接像素保持 0
    TASK_CHECK(closeFloat(
        got[static_cast<size_t>(3) * W + 6].x, 0.0f));
    // 右侧同物体像素可以正常收到脉冲
    TASK_CHECK(got[static_cast<size_t>(3) * W + 9].x > 1e-4f);

    // 法线断层：同一物体内相邻像素法线点积低于阈值即失效
    sss::Frame nf = makeFullFrame(9, 9, Vec3f(0, 0, 0), 4.0f, 0, 0);
    for (int x = 5; x < 9; ++x)
        for (int y = 0; y < 9; ++y)
            nf.at(x, y).normal = Vec3f(1, 0, 0);   // 与 (0,0,1) 点积为 0
    nf.at(7, 4).irradiance = Vec3f(1, 1, 1);
    sss::Options strict{ 10.0f, 10.0f, 100.0f, 0.5f };
    std::vector<Vec3f> ngot = sss::resolve(nf, profiles, strict);
    TASK_CHECK(closeFloat(ngot[static_cast<size_t>(4) * 9 + 3].x, 0.0f));
    sss::Options relaxed = strict;
    relaxed.normal_min_cos = -1.0f;
    std::vector<Vec3f> nopen = sss::resolve(nf, profiles, relaxed);
    TASK_CHECK(nopen[static_cast<size_t>(4) * 9 + 3].x > 1e-4f);

    // 普通局部材质（UINT32_MAX）：不扩散，直接 albedo*irr+spec
    sss::Frame lf = makeFullFrame(7, 7, Vec3f(0, 0, 0), 4.0f, 0,
                                  UINT32_MAX);
    lf.at(3, 3).irradiance = Vec3f(0.8f, 0.4f, 0.2f);
    lf.at(3, 3).albedo = Vec3f(0.5f, 0.5f, 0.5f);
    lf.at(3, 3).specular = Vec3f(0.3f, 0.2f, 0.1f);
    std::vector<Vec3f> lg = sss::resolve(lf, profiles, opt);
    TASK_CHECK(closeVec(lg[static_cast<size_t>(3) * 7 + 3],
                        Vec3f(0.4f, 0.2f, 0.1f) +
                            Vec3f(0.3f, 0.2f, 0.1f)));
    TASK_CHECK(closeVec(lg[static_cast<size_t>(0) * 7 + 0],
                        Vec3f(0, 0, 0)));
    return 0;
}

// 手工帧法线在比较前归一化到临时值；零法线无效；resolve 不改原帧
static int geo_normal_normalization_and_immutability() {
    const int W = 9, H = 3;
    sss::Frame f = makeFullFrame(W, H, Vec3f(0, 0, 0), 4.0f, 0, 0);
    // 接收像素单位法线 (1,0,0)，右侧 donor 用未归一化的 (1,0,1)
    f.at(3, 1).normal = Vec3f(1, 0, 0);
    f.at(4, 1).normal = Vec3f(1, 0, 1);
    f.at(4, 1).irradiance = Vec3f(1, 1, 1);
    // 零法线 donor：永远无效
    f.at(5, 1).normal = Vec3f(0, 0, 0);
    f.at(5, 1).irradiance = Vec3f(1, 1, 1);

    const sss::Frame original = f;   // 深拷贝，resolve 后逐字段比对

    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.4f, 0.4f, 0.4f), Vec3f(1, 1, 1) });
    const std::vector<sss::Profile> profiles = { prof };
    // 归一化后两点法线点积=1/sqrt2≈0.707；不比较 0.9 以上
    const sss::Options strict{ 10.0f, 10.0f, 100.0f, 0.9f };
    const sss::Options relaxed{ 10.0f, 10.0f, 100.0f, -1.0f };

    const std::vector<Vec3f> blocked = sss::resolve(f, profiles, strict);
    const std::vector<Vec3f> opened = sss::resolve(f, profiles, relaxed);
    const size_t recv = static_cast<size_t>(1) * W + 3;

    // 若不先归一化，原始点积为 1 会通过 0.9；归一化后 0.707 被挡
    TASK_CHECK(closeFloat(blocked[recv].x, 0.0f));
    TASK_CHECK(opened[recv].x > 1e-4f);

    // 原帧完全不变：法线仍是未归一化/零，照度与其它字段也不动
    TASK_CHECK(f.pixels.size() == original.pixels.size());
    for (size_t i = 0; i < f.pixels.size(); ++i) {
        const sss::Surface& a = f.pixels[i];
        const sss::Surface& b = original.pixels[i];
        TASK_CHECK(a.keep == b.keep);
        TASK_CHECK(closeVec(a.position, b.position));
        TASK_CHECK(closeVec(a.normal, b.normal));
        TASK_CHECK(closeVec(a.irradiance, b.irradiance));
        TASK_CHECK(closeVec(a.albedo, b.albedo));
        TASK_CHECK(closeVec(a.specular, b.specular));
        TASK_CHECK(a.object_id == b.object_id);
        TASK_CHECK(a.profile_id == b.profile_id);
    }
    TASK_CHECK(closeVec(f.at(4, 1).normal, Vec3f(1, 0, 1)));  // 未被原地归一化
    return 0;
}

// 两种焦距与视深下的实际扩散宽度比较
static int geo_focal_depth_width() {
    auto pulseFrame = [](float z) {
        sss::Frame f = makeFullFrame(17, 17, Vec3f(0, 0, 0), z, 0, 0);
        f.at(8, 8).irradiance = Vec3f(1, 1, 1);
        return f;
    };
    sss::Profile prof;
    prof.lobes.push_back(sss::Lobe{
        Vec3f(0.5f, 0.5f, 0.5f), Vec3f(1, 1, 1) });
    std::vector<sss::Profile> profiles = { prof };

    const sss::Options base{ 10.0f, 10.0f, 100.0f, -1.0f };
    const sss::Options wideFocal{ 20.0f, 20.0f, 100.0f, -1.0f };
    const sss::Options deep{ 10.0f, 10.0f, 100.0f, -1.0f };

    sss::Frame f10 = pulseFrame(10.0f);
    sss::Frame f20 = pulseFrame(20.0f);

    std::vector<Vec3f> rBase = sss::resolve(f10, profiles, base);
    std::vector<Vec3f> rFocal = sss::resolve(f10, profiles, wideFocal);
    std::vector<Vec3f> rDeep = sss::resolve(f20, profiles, deep);
    std::vector<Vec3f> refBase = referenceResolve(f10, profiles, base);

    // 先保证与独立参考一致（内部区域）
    for (int y = 4; y <= 12; ++y)
        for (int x = 4; x <= 12; ++x)
            TASK_CHECK(closeVec(rBase[static_cast<size_t>(y) * 17 + x],
                                refBase[static_cast<size_t>(y) * 17 + x]));

    auto at = [](const std::vector<Vec3f>& r, int x, int y) -> float {
        return r[static_cast<size_t>(y) * 17 + x].x;
    };

    // 用 RMS 展宽度量实际扩散宽度（变尺度离散核下比逐点相等更稳健）
    auto spread = [&](const std::vector<Vec3f>& r) {
        float num = 0.0f, den = 0.0f;
        for (int d = -6; d <= 6; ++d) {
            const float v = at(r, 8 + d, 8);
            num += static_cast<float>(d) * static_cast<float>(d) * v;
            den += v;
        }
        return std::sqrt(num / den);
    };
    const float sBase = spread(rBase);
    const float sFocal = spread(rFocal);
    const float sDeep = spread(rDeep);

    // 焦距加倍 -> 宽度显著变大；视深加倍 -> 宽度显著变小（理想各 2 倍，
    // 离散采样使比例打折，但单调性与显著差异必须成立）
    TASK_CHECK(sFocal > sBase * 1.3f);
    TASK_CHECK(sBase > sDeep * 1.2f);

    // 固定较远偏移上：宽焦距能量更大，深视面能量更小
    TASK_CHECK(at(rFocal, 8 + 2, 8) > at(rBase, 8 + 2, 8));
    TASK_CHECK(at(rBase, 8 + 2, 8) > at(rDeep, 8 + 2, 8));
    return 0;
}


}  // namespace


//---------------------------------------------------------------------
// 用例注册表
//---------------------------------------------------------------------
const task_case task_cases[] = {
    { "capture", "perspective_interpolation", cap_perspective },
    { "capture", "hdr_and_occlusion", cap_hdr_occlusion },
    { "capture", "keep_false_background", cap_keep_false },
    { "capture", "call_discipline", cap_call_discipline },
    { "capture", "frame_isolation_and_snapshot", cap_isolation_snapshot },
    { "capture", "normal_path_and_lifecycle", cap_normal_path_and_lifecycle },

    { "lobes", "two_lobe_rgb_pulse", lobe_two_lobe_pulse },
    { "lobes", "mixed_kernel_cross_term_counterexample",
      lobe_cross_term_counterexample },
    { "lobes", "constant_field", lobe_constant_field },
    { "lobes", "zero_sigma_and_1x1", lobe_zero_sigma_and_1x1 },

    { "geometry", "oblique_depth_backfill", geo_oblique_depth_backfill },
    { "geometry", "fractional_edge_backfill", geo_fractional_edge_backfill },
    { "geometry", "instance_material_normal_fault",
      geo_instance_material_normal },
    { "geometry", "normal_normalization_and_immutability",
      geo_normal_normalization_and_immutability },
    { "geometry", "focal_and_depth_width", geo_focal_depth_width },
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
