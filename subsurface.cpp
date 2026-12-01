//=====================================================================
//
// subsurface.cpp - 屏幕空间次表面散射的捕获与照度重建实现
//
//=====================================================================
#include "subsurface.h"

#include <cmath>
#include <stdexcept>


namespace {

inline bool finite3(const Vec3f& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// 把法线归一化到临时值；零长度或非有限返回 false（不修改原帧）
inline bool unitNormal(const Vec3f& n, Vec3f& out) {
    if (!finite3(n)) return false;
    const float len = vector_length(n);
    if (!(len > 0.0f)) return false;
    out = n / len;
    return true;
}

}  // namespace


//---------------------------------------------------------------------
// 捕获路径
//---------------------------------------------------------------------

void SubsurfaceRenderHelp::BeginSubsurface(const Vec3f& background) {
    if (_sss_capturing) {
        throw std::logic_error("BeginSubsurface: capture already active");
    }
    if (_frame_buffer == NULL) {
        throw std::logic_error("BeginSubsurface: device not initialized");
    }
    const size_t count =
        static_cast<size_t>(_fb_width) * static_cast<size_t>(_fb_height);
    _sss_capturing = true;
    _sss_background = background;
    _sss_surfaces.assign(count, sss::Surface());   // 独立清空的附件
    _sss_depth.assign(count, 0.0f);                // 独立清空的 1/w 深度
}

void SubsurfaceRenderHelp::SetSubsurfaceShader(sss::SubsurfaceShader shader) {
    _sss_shader = std::move(shader);
}

sss::Frame SubsurfaceRenderHelp::EndSubsurface() {
    if (!_sss_capturing) {
        throw std::logic_error("EndSubsurface: no active capture");
    }
    sss::Frame frame;
    frame.width = _fb_width;
    frame.height = _fb_height;
    frame.background = _sss_background;
    frame.pixels = _sss_surfaces;       // 拥有型拷贝，随后释放本设备附件

    cancelCapture();
    return frame;
}

void SubsurfaceRenderHelp::cancelCapture() {
    _sss_capturing = false;
    _sss_shader = nullptr;              // 释放回调持有的外部输入
    std::vector<sss::Surface>().swap(_sss_surfaces);
    std::vector<float>().swap(_sss_depth);
}

// 以下三个操作取消未结束的捕获，再执行原有行为
void SubsurfaceRenderHelp::Reset() {
    cancelCapture();
    RenderHelp::Reset();
}

void SubsurfaceRenderHelp::Init(int width, int height) {
    cancelCapture();
    RenderHelp::Init(width, height);
}

void SubsurfaceRenderHelp::Clear() {
    cancelCapture();
    RenderHelp::Clear();
}

bool SubsurfaceRenderHelp::depthTestWrite(int x, int y, float rhw) {
    if (!_sss_capturing) {
        return RenderHelp::depthTestWrite(x, y, rhw);
    }
    const size_t index = static_cast<size_t>(y) * _fb_width + x;
    _sss_last_old_depth = _sss_depth[index];   // 供 keep=false 时回滚
    if (rhw < _sss_depth[index]) return false; // 仍用原来的 1/w，相等通过
    _sss_depth[index] = rhw;
    return true;
}

void SubsurfaceRenderHelp::submitPixel(int x, int y, ShaderContext& input) {
    if (!_sss_capturing) {
        RenderHelp::submitPixel(x, y, input);
        return;
    }
    if (!_sss_shader) return;

    // 深度已获胜：几何与浮点材质在这一次回调里整体提交（深度失败不会到这里）
    const sss::Surface surface = _sss_shader(input);
    const size_t index = static_cast<size_t>(y) * _fb_width + x;

    if (!surface.keep) {
        // keep=false 不占深度：还原测试前的 1/w，也不覆盖已有表面
        _sss_depth[index] = _sss_last_old_depth;
        return;
    }

    // 法线非零时写入前归一化（原 ShaderContext 与原帧均不改动）
    sss::Surface stored = surface;
    Vec3f unit;
    if (unitNormal(stored.normal, unit)) {
        stored.normal = unit;
    }
    _sss_surfaces[index] = stored;     // 相等深度后提交覆盖
}


//---------------------------------------------------------------------
// resolve：参数校验
//---------------------------------------------------------------------
namespace sss {

static void validate(const Frame& frame,
                     const std::vector<Profile>& profiles,
                     const Options& options) {
    if (frame.width <= 0 || frame.height <= 0) {
        throw std::invalid_argument("resolve: frame dimensions must be positive");
    }
    if (frame.pixels.size() !=
        static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height)) {
        throw std::invalid_argument("resolve: pixel count does not match dimensions");
    }
    if (!finite3(frame.background)) {
        throw std::invalid_argument("resolve: background must be finite");
    }
    if (!std::isfinite(options.focal_x) || options.focal_x <= 0.0f ||
        !std::isfinite(options.focal_y) || options.focal_y <= 0.0f) {
        throw std::invalid_argument("resolve: focal lengths must be positive finite");
    }
    if (!std::isfinite(options.depth_limit) || options.depth_limit < 0.0f) {
        throw std::invalid_argument("resolve: depth_limit must be non-negative finite");
    }
    if (!std::isfinite(options.normal_min_cos) ||
        options.normal_min_cos < -1.0f || options.normal_min_cos > 1.0f) {
        throw std::invalid_argument("resolve: normal_min_cos must be within [-1, 1]");
    }
    for (const Profile& profile : profiles) {
        if (profile.lobes.empty() || profile.lobes.size() > 4) {
            throw std::invalid_argument("resolve: profile must have 1 to 4 lobes");
        }
        Vec3f sums(0.0f, 0.0f, 0.0f);
        for (const Lobe& lobe : profile.lobes) {
            if (!finite3(lobe.sigma) ||
                lobe.sigma.x < 0.0f || lobe.sigma.y < 0.0f ||
                lobe.sigma.z < 0.0f) {
                throw std::invalid_argument("resolve: sigma must be non-negative finite");
            }
            if (!finite3(lobe.weight) ||
                lobe.weight.x < 0.0f || lobe.weight.y < 0.0f ||
                lobe.weight.z < 0.0f) {
                throw std::invalid_argument(
                    "resolve: lobe weight must be non-negative finite");
            }
            sums += lobe.weight;
        }
        for (int ch = 0; ch < 3; ++ch) {
            if (std::fabs(sums[ch] - 1.0f) > 2e-6f) {
                throw std::invalid_argument(
                    "resolve: lobe weights must sum to 1 per channel");
            }
        }
    }
    for (const Surface& s : frame.pixels) {
        if (!s.keep) continue;
        if (s.profile_id != UINT32_MAX &&
            s.profile_id >= profiles.size()) {
            throw std::invalid_argument("resolve: profile_id out of range");
        }
    }
}


//---------------------------------------------------------------------
// resolve：两遍分离高斯照度重建
//---------------------------------------------------------------------
std::vector<Vec3f> resolve(const Frame& frame,
                           const std::vector<Profile>& profiles,
                           const Options& options) {
    validate(frame, profiles, options);

    const int W = frame.width;
    const int H = frame.height;
    const size_t N = static_cast<size_t>(W) * static_cast<size_t>(H);

    // 固定 13 个采样 k=-6..6, t=k/2；分母固定为这 13 个权重之和
    float sampleT[13];
    float sampleW[13];
    float weightSum = 0.0f;
    for (int k = -6; k <= 6; ++k) {
        const float t = k * 0.5f;
        const float w = std::exp(-t * t * 0.5f);
        sampleT[k + 6] = t;
        sampleW[k + 6] = w;
        weightSum += w;
    }

    // 原始帧单位法线的临时缓存：手工帧的非零法线也在比较前归一化
    std::vector<Vec3f> unitNormals(N);
    std::vector<bool> normalValid(N, false);
    for (size_t i = 0; i < N; ++i) {
        Vec3f u;
        if (frame.pixels[i].keep && unitNormal(frame.pixels[i].normal, u)) {
            unitNormals[i] = u;
            normalValid[i] = true;
        }
    }

    // 逐 donor 判断（不先插值几何）：在图内、有表面、同 object/profile、
    // 视深差不超过 depth_limit、原始单位法线点积不低于 normal_min_cos
    auto geometryValid = [&](const Surface& center, size_t centerIndex,
                             int xx, int yy) -> bool {
        if (xx < 0 || xx >= W || yy < 0 || yy >= H) return false;
        const size_t di = static_cast<size_t>(yy) * W + xx;
        const Surface& s = frame.pixels[di];
        if (!s.keep) return false;
        if (s.object_id != center.object_id ||
            s.profile_id != center.profile_id) return false;
        // 非有限表面属性的 donor 视为无效
        if (!finite3(s.position) || !finite3(center.position) ||
            !finite3(s.irradiance) || !finite3(s.albedo) ||
            !finite3(s.specular)) {
            return false;
        }
        if (std::fabs(s.position.z - center.position.z) >
            options.depth_limit) {
            return false;
        }
        if (!normalValid[di] || !normalValid[centerIndex]) return false;
        return vector_dot(unitNormals[di], unitNormals[centerIndex]) >=
               options.normal_min_cos;
    };

    // 一次双线性重建：四个角 donor 各自判断，无效角的那份权重回退中心照度，
    // 不删除后重归一化
    auto bilinear = [&](float fx, float fy, int channel,
                        const Surface& center, size_t centerIndex,
                        const std::vector<Vec3f>& source, float centerValue)
            -> float {
        const int x0 = static_cast<int>(std::floorf(fx));
        const int y0 = static_cast<int>(std::floorf(fy));
        const float tx = fx - static_cast<float>(x0);
        const float ty = fy - static_cast<float>(y0);
        const int x1 = x0 + 1;
        const int y1 = y0 + 1;
        const float cornerW[4] = {
            (1.0f - tx) * (1.0f - ty),
            tx * (1.0f - ty),
            (1.0f - tx) * ty,
            tx * ty
        };
        const int cornerX[4] = { x0, x1, x0, x1 };
        const int cornerY[4] = { y0, y0, y1, y1 };
        float accum = 0.0f;
        for (int q = 0; q < 4; ++q) {
            const int xx = cornerX[q];
            const int yy = cornerY[q];
            if (geometryValid(center, centerIndex, xx, yy)) {
                accum += cornerW[q] *
                         source[static_cast<size_t>(yy) * W + xx][channel];
            } else {
                accum += cornerW[q] * centerValue;
            }
        }
        return accum;
    };

    // 水平遍的输入：原始帧 irradiance（空像素填 0，且永远不会成为有效 donor）
    std::vector<Vec3f> frameIrr(N, Vec3f(0.0f, 0.0f, 0.0f));
    for (size_t i = 0; i < N; ++i) {
        if (frame.pixels[i].keep) frameIrr[i] = frame.pixels[i].irradiance;
    }

    std::vector<Vec3f> output(N);
    std::vector<Vec3f> diffuse(N, Vec3f(0.0f, 0.0f, 0.0f));

    // 空像素与普通局部材质先定型，其余像素按 Profile 走扩散
    for (size_t i = 0; i < N; ++i) {
        const Surface& s = frame.pixels[i];
        if (!s.keep) {
            output[i] = frame.background;
        } else if (s.profile_id == UINT32_MAX) {
            output[i] = s.albedo * s.irradiance + s.specular;
        }
    }

    // 每个 Profile 的每瓣：先整图水平一遍，再对该 Profile 的像素纵向一遍，
    // 全部瓣各自完成两遍后才按权重混合，避免先混合再纵向产生跨瓣交叉项
    for (uint32_t pi = 0; pi < profiles.size(); ++pi) {
        const Profile& profile = profiles[pi];

        for (const Lobe& lobe : profile.lobes) {
            std::vector<Vec3f> horizontal(N, Vec3f(0.0f, 0.0f, 0.0f));

            // ---- 水平遍：读原始帧 irradiance，几何判断也读原始帧 ----
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const size_t i = static_cast<size_t>(y) * W + x;
                    const Surface& p = frame.pixels[i];
                    if (!p.keep || p.profile_id != pi) continue;
                    // 视空间约定 position.z > 0；异常深度不扩散，退化为中心照度
                    const bool depthOk =
                        std::isfinite(p.position.z) && p.position.z > 0.0f;
                    for (int ch = 0; ch < 3; ++ch) {
                        const float centerValue = p.irradiance[ch];
                        const float sigma = lobe.sigma[ch];
                        if (sigma == 0.0f || !depthOk) {
                            horizontal[i][ch] = centerValue;  // 零宽度取中心
                            continue;
                        }
                        const float radius =
                            sigma * options.focal_x / p.position.z;
                        float accum = 0.0f;
                        for (int q = 0; q < 13; ++q) {
                            const float fx =
                                static_cast<float>(x) + sampleT[q] * radius;
                            accum += sampleW[q] *
                                     bilinear(fx, static_cast<float>(y),
                                              ch, p, i, frameIrr, centerValue);
                        }
                        horizontal[i][ch] = accum / weightSum;
                    }
                }
            }

            // ---- 垂直遍：读本瓣水平结果，几何判断仍读原始帧 ----
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    const size_t i = static_cast<size_t>(y) * W + x;
                    const Surface& p = frame.pixels[i];
                    if (!p.keep || p.profile_id != pi) continue;
                    const bool depthOk =
                        std::isfinite(p.position.z) && p.position.z > 0.0f;
                    for (int ch = 0; ch < 3; ++ch) {
                        const float centerValue = horizontal[i][ch];
                        const float sigma = lobe.sigma[ch];
                        if (sigma == 0.0f || !depthOk) {
                            diffuse[i][ch] += lobe.weight[ch] * centerValue;
                            continue;
                        }
                        const float radius =
                            sigma * options.focal_y / p.position.z;
                        float accum = 0.0f;
                        for (int q = 0; q < 13; ++q) {
                            const float fy =
                                static_cast<float>(y) + sampleT[q] * radius;
                            accum += sampleW[q] *
                                     bilinear(static_cast<float>(x), fy,
                                              ch, p, i, horizontal, centerValue);
                        }
                        diffuse[i][ch] +=
                            lobe.weight[ch] * (accum / weightSum);
                    }
                }
            }
        }
    }

    // 镜面和底色不参与扩散：albedo * 扩散照度 + specular
    for (size_t i = 0; i < N; ++i) {
        const Surface& s = frame.pixels[i];
        if (s.keep && s.profile_id != UINT32_MAX) {
            output[i] = s.albedo * diffuse[i] + s.specular;
        }
    }

    return output;
}

}  // namespace sss
