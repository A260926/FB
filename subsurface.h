//=====================================================================
//
// subsurface.h - 屏幕空间次表面散射 (Screen-Space Subsurface Scattering)
//
// 在 RenderHelp 的可编程管线上增加一条独立的捕获路径：复用原有顶点着色器、
// ShaderContext 透视 varying、Edge Equation 光栅覆盖与 1/w 深度测试，把每个
// 获胜像素的视空间几何与浮点材质整体记录成 sss::Surface，再由 resolve() 做
// 带轮廓保护的两遍分离高斯照度重建。普通 PixelShader 路径的行为完全不变。
//
// 仅使用 C++17 标准库与仓内 RenderHelp.h。
//
//=====================================================================
#ifndef _SUBSURFACE_H_
#define _SUBSURFACE_H_

#include <cstdint>
#include <functional>
#include <vector>

#include "RenderHelp.h"


namespace sss {


// 单个可见像素的表面样本：几何与浮点材质必须一起提交，不能先裁色
struct Surface {
    bool keep = false;            // false 表示空像素（无可见表面）
    Vec3f position;               // 视空间位置，相机看向 +z，position.z > 0
    Vec3f normal;                 // 视空间单位法线，写入时归一化，不允许为零
    Vec3f irradiance;             // 入射照度（漫反射反照率之外的部分），线性 RGB
    Vec3f albedo;                 // 漫反射反照率/底色，线性 RGB
    Vec3f specular;               // 油亮高光，线性 RGB，不参与扩散
    uint32_t object_id = 0;       // 实例/物体编号，扩散只在同一编号内传播
    uint32_t profile_id = 0;      // Profile 下标，UINT32_MAX 表示普通局部材质
};


// 一瓣高斯散射：世界长度 sigma 与逐通道混合权重 weight
struct Lobe {
    Vec3f sigma;                  // 三个世界长度（RGB 各自的散射尺度），非负
    Vec3f weight;                 // RGB 权重，非负，同一 Profile 内逐通道求和为 1
};


// 一个散射材质剖面，1 至 4 瓣
struct Profile {
    std::vector<Lobe> lobes;
};


// resolve 的可调参数
struct Options {
    float focal_x = 0.0f;         // 水平像素焦距，必须为正
    float focal_y = 0.0f;         // 垂直像素焦距，必须为正
    float depth_limit = 0.0f;     // 允许的视深差绝对值上限，非负视空间长度
    float normal_min_cos = 0.0f;  // donor 法线点积下限，范围 [-1, 1]
};


// 一次捕获得到的拥有型快照
struct Frame {
    int width = 0;
    int height = 0;
    Vec3f background;             // 空像素输出颜色
    std::vector<Surface> pixels;  // 按行排列，大小 width * height

    const Surface& at(int x, int y) const { return pixels[y * width + x]; }
    Surface& at(int x, int y) { return pixels[y * width + x]; }
};


// 次表面像素着色器：从插值后的 ShaderContext 计算当前像素的表面属性
typedef std::function<Surface(const ShaderContext&)> SubsurfaceShader;


// 两遍分离高斯照度重建，返回按行排列的线性 RGB（不量化、不色调映射）
std::vector<Vec3f> resolve(const Frame& frame,
                           const std::vector<Profile>& profiles,
                           const Options& options);


}  // namespace sss


//---------------------------------------------------------------------
// RenderHelp 的次表面散射扩展
//---------------------------------------------------------------------
class RenderHelp;


class SubsurfaceRenderHelp : public RenderHelp {
public:
    using RenderHelp::RenderHelp;

    // 开始一次捕获：独立清空专用深度与表面附件，不触碰普通帧的颜色与深度。
    // 重复开始会抛 std::logic_error。
    void BeginSubsurface(const Vec3f& background);

    // 安装捕获回调；未开始捕获时调用也允许，但只在捕获期间生效
    void SetSubsurfaceShader(sss::SubsurfaceShader shader);

    // 结束捕获，返回拥有型快照；之后任何状态变化都不会影响已返回的帧。
    // 未开始就结束抛 std::logic_error。
    sss::Frame EndSubsurface();

    // 这三个操作会取消尚未结束的捕获
    void Reset();
    void Init(int width, int height);
    void Clear();

protected:
    // 复用 RenderHelp 的 Edge Equation、透视插值与覆盖，仅替换深度附件和落点
    bool depthTestWrite(int x, int y, float rhw) override;
    void submitPixel(int x, int y, ShaderContext& input) override;

private:
    bool _sss_capturing = false;
    sss::SubsurfaceShader _sss_shader;
    Vec3f _sss_background;
    std::vector<sss::Surface> _sss_surfaces;   // 按行排列的捕获附件
    std::vector<float> _sss_depth;             // 独立 1/w 深度附件
    float _sss_last_old_depth = 0.0f;          // keep=false 时回滚深度用

    void cancelCapture();
};


#endif  // _SUBSURFACE_H_
