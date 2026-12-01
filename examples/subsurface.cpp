//=====================================================================
//
// examples/subsurface.cpp - 屏幕空间次表面散射对照例程
//
// 96x64：相邻的两个不同物体，各自带彩色漫反射亮斑与窄镜面高光。
// 漫反射亮斑经 resolve 柔和扩散，镜面高光保持锐利不参与扩散。
// 用法：subsurface <输出 BMP 路径>
//
//=====================================================================
#include "subsurface.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>


namespace {

constexpr int W = 96;
constexpr int H = 64;

// ShaderContext varying 键
constexpr int KEY_NDC = 0;
constexpr int KEY_NRM = 1;
constexpr int KEY_OBJ = 2;
constexpr int KEY_PROF = 3;

const Vec3f BACKGROUND(0.02f, 0.02f, 0.03f);
const Vec3f BASE_IRR(0.50f, 0.45f, 0.42f);

// 左物体（皮肤质感）与右物体（冷色质感）
const Vec3f ALBEDO_A(0.90f, 0.55f, 0.45f);
const Vec3f ALBEDO_B(0.40f, 0.60f, 0.80f);
const Vec3f SPOT_A(3.0f, 1.2f, 0.6f);    // HDR 暖色亮斑
const Vec3f SPOT_B(0.6f, 1.4f, 3.0f);    // HDR 冷色亮斑
const Vec3f SPEC(5.0f, 5.0f, 5.0f);      // 窄镜面高光

// 像素坐标（整数索引代表像素中心，故统一加 0.5）
struct Pxy { float x, y; };
Pxy pixelCenter(int ix, int iy) { return { ix + 0.5f, iy + 0.5f }; }

// 彩色漫反射亮斑：高斯，参与扩散
Vec3f diffuseSpot(const Pxy& p, Pxy center, float radius, const Vec3f& color) {
    const float d2 = (p.x - center.x) * (p.x - center.x) +
                     (p.y - center.y) * (p.y - center.y);
    return color * std::exp(-d2 / (2.0f * radius * radius));
}

// 窄镜面高光：硬边小盘，不参与扩散
Vec3f specDisk(const Pxy& p, Pxy center, float radius) {
    const float dx = p.x - center.x;
    const float dy = p.y - center.y;
    return (dx * dx + dy * dy <= radius * radius) ? SPEC : Vec3f(0, 0, 0);
}

struct ObjectCfg {
    uint32_t object_id;
    uint32_t profile_id;
    Vec3f albedo;
    Pxy spotCenter;
    Vec3f spotColor;
    Pxy specCenter;
};

// 一个 NDC 矩形四角（w=1，clip z 取 0.5 通过 CVV；视空间深度由着色器另给）
struct Quad {
    Vec4f clip[4];
    Vec2f ndc[4];
};

Quad makeQuad(float x0, float x1, float y0, float y1) {
    Quad q;
    q.ndc[0] = Vec2f(x0, y0);
    q.ndc[1] = Vec2f(x1, y0);
    q.ndc[2] = Vec2f(x1, y1);
    q.ndc[3] = Vec2f(x0, y1);
    for (int i = 0; i < 4; ++i)
        q.clip[i] = Vec4f(q.ndc[i].x, q.ndc[i].y, 0.5f, 1.0f);
    return q;
}

void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

}  // namespace


int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("usage: %s <output.bmp>\n", argv[0]);
        return 1;
    }

    SubsurfaceRenderHelp dev(W, H);

    // 两个相邻物体：左 x∈[-1,0]，右 x∈[0,1]，上下留出背景带
    const Quad quadA = makeQuad(-1.0f, 0.0f, -0.75f, 0.75f);
    const Quad quadB = makeQuad(0.0f, 1.0f, -0.75f, 0.75f);

    // 镜面小盘远离各自的漫反射亮斑，保证落点处于常量照度区，便于精确核对
    const ObjectCfg cfgA = {
        0, 0, ALBEDO_A, pixelCenter(18, 32), SPOT_A, pixelCenter(42, 52)
    };
    const ObjectCfg cfgB = {
        1, 1, ALBEDO_B, pixelCenter(70, 32), SPOT_B, pixelCenter(52, 12)
    };

    auto installShaders = [&](const Quad& quad,
                              const std::array<int, 3>& tri,
                              const ObjectCfg& cfg) {
        dev.SetVertexShader([&, tri](int index, ShaderContext& out) -> Vec4f {
            const int corner = tri[index];
            out.varying_vec2f[KEY_NDC] = quad.ndc[corner];
            out.varying_vec3f[KEY_NRM] = Vec3f(0, 0, 1);
            out.varying_float[KEY_OBJ] =
                static_cast<float>(cfg.object_id);
            out.varying_float[KEY_PROF] =
                static_cast<float>(cfg.profile_id);
            return quad.clip[corner];
        });
        dev.SetSubsurfaceShader(
            [&](const ShaderContext& in) -> sss::Surface {
                const Vec2f ndc = in.varying_vec2f.at(KEY_NDC);
                // NDC -> 像素中心坐标
                const Pxy p{ (ndc.x + 1.0f) * W * 0.5f,
                             (1.0f - ndc.y) * H * 0.5f };
                sss::Surface s;
                s.keep = true;
                s.position = Vec3f(ndc.x, ndc.y, 5.0f);
                s.normal = in.varying_vec3f.at(KEY_NRM);
                s.irradiance = BASE_IRR +
                    diffuseSpot(p, cfg.spotCenter, 4.0f, cfg.spotColor);
                s.albedo = cfg.albedo;
                s.specular = specDisk(p, cfg.specCenter, 2.0f);
                s.object_id = static_cast<uint32_t>(
                    in.varying_float.at(KEY_OBJ));
                s.profile_id = static_cast<uint32_t>(
                    in.varying_float.at(KEY_PROF));
                return s;
            });
    };

    // 每个四边形拆成两个三角形 (0,1,2) 与 (2,3,0)
    const std::array<int, 3> tri0 = { 0, 1, 2 };
    const std::array<int, 3> tri1 = { 2, 3, 0 };

    dev.BeginSubsurface(BACKGROUND);
    installShaders(quadA, tri0, cfgA);
    dev.DrawPrimitive();
    installShaders(quadA, tri1, cfgA);
    dev.DrawPrimitive();
    installShaders(quadB, tri0, cfgB);
    dev.DrawPrimitive();
    installShaders(quadB, tri1, cfgB);
    dev.DrawPrimitive();
    const sss::Frame frame = dev.EndSubsurface();

    // 两个剖面：不同瓣宽，权重逐通道和为 1
    sss::Profile skin;
    skin.lobes.push_back(sss::Lobe{
        Vec3f(0.45f, 0.30f, 0.20f), Vec3f(0.6f, 0.6f, 0.6f) });
    skin.lobes.push_back(sss::Lobe{
        Vec3f(1.10f, 0.80f, 0.55f), Vec3f(0.4f, 0.4f, 0.4f) });
    sss::Profile cool;
    cool.lobes.push_back(sss::Lobe{
        Vec3f(0.30f, 0.40f, 0.60f), Vec3f(0.5f, 0.5f, 0.5f) });
    cool.lobes.push_back(sss::Lobe{
        Vec3f(0.80f, 1.00f, 1.40f), Vec3f(0.5f, 0.5f, 0.5f) });
    const std::vector<sss::Profile> profiles = { skin, cool };

    const sss::Options options{ 60.0f, 60.0f, 1.0f, 0.5f };
    const std::vector<Vec3f> image = sss::resolve(frame, profiles, options);

    // 一份把镜面清零的对照帧：镜面不参与扩散，两次 resolve 的差只能是镜面本身
    sss::Frame frameNoSpec = frame;
    for (sss::Surface& s : frameNoSpec.pixels) s.specular = Vec3f(0, 0, 0);
    const std::vector<Vec3f> imageNoSpec =
        sss::resolve(frameNoSpec, profiles, options);

    auto px = [&](const std::vector<Vec3f>& img, int x, int y) -> const Vec3f& {
        return img[static_cast<size_t>(y) * W + x];
    };

    // ---- 写图前核对至少三处浮点结果 ----
    // 1) 背景带空像素：精确等于背景色
    const Vec3f& empty = px(image, 48, 2);
    require(std::fabs(empty.x - BACKGROUND.x) < 1e-6f &&
            std::fabs(empty.y - BACKGROUND.y) < 1e-6f &&
            std::fabs(empty.z - BACKGROUND.z) < 1e-6f,
            "empty pixel must equal background");

    // 2) 镜面盘中心：两次 resolve 之差必须精确等于完整、未被模糊的镜面高光
    const Vec3f specDelta =
        px(image, 42, 52) - px(imageNoSpec, 42, 52);
    require(std::fabs(specDelta.x - SPEC.x) < 1e-6f &&
            std::fabs(specDelta.y - SPEC.y) < 1e-6f &&
            std::fabs(specDelta.z - SPEC.z) < 1e-6f,
            "specular must stay sharp on the highlight disk");

    // 3) 镜面盘外：差值精确为 0，镜面能量没有任何扩散
    const Vec3f outsideDelta =
        px(image, 46, 52) - px(imageNoSpec, 46, 52);
    require(std::fabs(outsideDelta.x) < 1e-6f &&
            std::fabs(outsideDelta.y) < 1e-6f &&
            std::fabs(outsideDelta.z) < 1e-6f,
            "specular must not bleed outside its disk");

    // 4) 漫反射亮斑外的相邻像素收到扩散能量，远像素没有
    const Vec3f& bleed = px(imageNoSpec, 24, 32);
    const Vec3f& far = px(imageNoSpec, 5, 32);
    require(bleed.x > far.x + 1e-4f,
            "diffuse spot must bleed into neighbouring pixels");

    std::printf("CHECK empty=(%.5f,%.5f,%.5f) background=(%.5f,%.5f,%.5f)\n",
                empty.x, empty.y, empty.z, BACKGROUND.x, BACKGROUND.y,
                BACKGROUND.z);
    std::printf("CHECK spec_delta=(%.5f,%.5f,%.5f) expected=(%.5f,%.5f,%.5f)\n",
                specDelta.x, specDelta.y, specDelta.z, SPEC.x, SPEC.y,
                SPEC.z);
    std::printf("CHECK outside_delta=(%.6f,%.6f,%.6f) expected=0\n",
                outsideDelta.x, outsideDelta.y, outsideDelta.z);
    std::printf("CHECK diffuse bleed.r=%.5f far.r=%.5f\n", bleed.x, far.x);

    // ---- c/(1+c) 色调映射后用原 Bitmap 写图（不量化 resolve 的返回值）----
    Bitmap bmp(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const Vec3f& linear = px(image, x, y);
            const Vec3f mapped(linear.x / (1.0f + linear.x),
                               linear.y / (1.0f + linear.y),
                               linear.z / (1.0f + linear.z));
            bmp.SetPixel(x, y, Vec4f(mapped.x, mapped.y, mapped.z, 1.0f));
        }
    }
    if (!bmp.SaveFile(argv[1])) {
        std::printf("failed to write %s\n", argv[1]);
        return 2;
    }
    std::printf("SUBSURFACE_EXAMPLE wrote %s (%dx%d)\n", argv[1], W, H);
    return 0;
}
