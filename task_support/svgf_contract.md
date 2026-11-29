# CPU 低采样漫反射后处理

新增 libs/yocto/yocto_svgf.h/.cpp，namespace yocto，不使用 OIDN 或新依赖。公开数据和入口如下，额外私有数据可自行安排：
```cpp
struct svgf_frame {
 int width=0,height=0; uint64_t sequence=0; bool camera_cut=false;
 vector<vec3f> radiance,albedo,normal;
 vector<float> depth,previous_depth;
 vector<vec2f> previous_pixel;
 vector<int> instance;
};
struct svgf_settings {
 float alpha=.2f, moments_alpha=.2f, depth_relative=.01f;
 float normal_cos=.9f, phi_luminance=4, phi_depth=1;
 int iterations=3;
};
struct svgf_result {
 image_data image;
 vector<vec3f> feedback;
 vector<float> moment1,moment2,variance;
 vector<int> history_length;
};
class svgf_filter {
 public:
 svgf_result resolve(const svgf_frame&,const svgf_settings& = {});
 void reset();
};
svgf_frame make_svgf_frame(const scene_data&,const trace_params&,
                         const camera_data& previous_camera,
                         uint64_t sequence,bool camera_cut=false);
```

`radiance` 是当前帧独立的线性 RGB 样本均值，不是沿多帧累计的图。背景 instance=-1，背景直接返回当前颜色、不加入历史或空间邻域。有效表面 instance>=0，depth 是当前相机空间 -Z 深度；normal 是单位世界几何法线。previous_pixel 在上一张图中的像素中心索引空间，整数 (i,j) 就是该像素中心；previous_depth 是同一当前世界点在旧相机里的 -Z 深度。越界和旧相机背后的投影用 previous_depth<=0 表示不复用，不作为整帧异常。没有 jitter/exposure 参数。

下面的标量运算使用 double 累加再保存 float，颜色逐分量处理。亮度 Y=(R+2G+B)/4。先去反照率：E=C/max(albedo,1e-3)，不对 HDR 截断。正有效表面 radiance/albedo 分量非负有限，深度>0；黑色 albedo 合法。历史与空间滤波都在 E 的域里进行，最后显示颜色才乘当前 albedo。`feedback` 也在 E 域。

重投影只读上一帧快照。对 previous_pixel 的双线性四 tap，先逐个拒绝：坐标越界、instance不同、normal dot 小于 normal_cos、abs(old_depth-previous_depth)>max(1e-4,depth_relative*max(old_depth,previous_depth))。保留 tap 的原双线性权重再归一，分别重建旧 feedback、moment1/moment2 和 history_length。历史长度取重建结果向下取整再加1，并上限32。没有有效 tap 时长度1、E_temporal=E、m1=Y(E)、m2=Y(E)^2。不要插值深度/ID后统一判定，也不要在一次扫描中读到刚更新的当前历史。

有历史时 a=max(alpha,1/history_length)，b=max(moments_alpha,1/history_length)。E_temporal=(1-a)*E_history+a*E；m1=(1-b)*m1_history+b*Y(E)；m2 同理混合当前 Y(E)^2。时间方差 v=max(m2-m1^2,0)。这两份矩属于原始当前样本的时间统计，不能改成最终空间滤波颜色的矩。

长度<4时，用当前 E 的 3x3 同instance、满足 normal_cos、且深度差<=max(1e-4,depth_relative*max(两深度)) 的像素，等权求亮度的总体方差；v 改为该方差乘 4/history_length。若只有中心则是0。这个 bootstrap 只替换方差，不覆盖时间矩或 E_temporal。它为刚露出的表面提供空间噪声尺度，不把小样本的零时间方差当成无噪声。

空间滤波做 iterations 层 à-trous（1..5），第 k 层步长2^k，输入为上一层的 E 和 v，第一层输入是 E_temporal 和 bootstrap 后的 v。每层读取不可变输入，不能原地扫描。核为 [1,4,6,4,1] 的二维乘积，按位置偏移采5x5。背景、不同instance和normal dot<normal_cos直接排除。其余权重为核值乘 exp(-abs(Y(Ep)-Y(Eq))/(phi_luminance*sqrt(max(vp,0))+1e-4))，再乘 exp(-abs(dp-dq)/(phi_depth*2^k+1e-4))；这里 v_p 只用中心的上一层方差，不偷换成当前累计输出，也不把 normal_dot 再乘进来。中心权重正且有限。颜色按权重归一；方差按 sum(w²*vq)/(sum(w)²) 传播，不能像颜色一样线性平均方差。离图像边界的 tap 跳过，不 clamp 重复边缘。

resolve 的 image 是末层 E 乘当前albedo，alpha固定1。variance 返回末层方差；feedback 始终保存第一层 E，作为下一帧重投影来源，不能保存末层，也不能保存乘过albedo的结果。moment1/moment2/history_length 是本轮时间阶段的结果。第一次调用、sequence非紧邻递增、camera_cut、尺寸变化或reset后丢弃历史。每实例独立拥有全部历史与结果；调用方修改输入或返回值不污染后续帧。

数组长度不对、尺寸非正或乘积溢出、有效表面的坏normal/非有限radiance/albedo/depth、非法settings，抛 invalid_argument，保留原历史。settings要求0<alpha,moments_alpha<=1，depth_relative>=0，-1<=normal_cos<=1，phi_luminance和phi_depth>0，均有限。previous_pixel中非有限或previous_depth<=0只表示不可重投影。无效背景的几何字段不参与检查。sequence 最大值之后不能溢出当相邻。失败后的同sequence重试应等于未发生失败。

生产适配器 make_svgf_frame 为不透明 matte 三角网格、静态几何和针孔透视相机服务，主变化是相机运动。当前噪声图由原 trace_image/trace_samples 的 naive 路径计算，每帧用 params.seed 独立起步，不能拿旧trace_state的累积图冒充。中心几何通道另用无抖动像素中心射线，经原 eval_camera、intersect_scene_bvh、eval_position、eval_element_normal 和材质取值取得；实际相机的projection和aspect用于旧相机投影，不写固定焦距公式。相机 aperture 必须0，orthographic暂不支持。trace_params的分辨率、samples、bounces、seed有效，params.noparallel可控制线程；适配器使用原naive积分器。当前相机及 previous_camera 的刚体frame和正film/lens/aspect需校验，旧相机位于表面背后的点可拒绝重用。反照率使用真实材质色，法线用几何法线而非多样本平均normal，instance为真实场景实例下标。范围内不含透明、法线图、贴图和物体动画；不扩展文件格式/CUDA。现有渲染/外部OIDN入口保持原行为。

checks/svgf.cpp 通过 task_support/check.h 注册 moments、wavelet、render 三组，不定义main。用独立小数组算出部分四tap被拒后的时间矩、非零bootstrap、至少两层的权重平方方差和第一/末层差异；构造下一帧可区分反馈层错误的序列。覆盖反照率不连续但照度相同、遮挡揭露、背景、边界tap、零方差、换尺寸/sequence/cut/reset、失败后重试、输入输出修改和两对象交错。数值参照不调用新增实现，正常尺度容差2e-5；真实生产路径构造带异色面和遮挡前景的至少三帧相机移动场景，核对世界法线/ID/旧深度及投影，再与固定高spp图比较稳定漫反射区域的MSE，并检查边缘不串色。固定seed、固定稳定区域和比较帧，至少一段序列的filtered MSE应小于raw MSE，打印两者值和参照spp；不要宣称任意场景都降噪。

examples/svgf.cpp 接收输出目录，生成上述静态场景和移动相机，调用生产适配器和filter，写 raw.ppm、filtered.ppm（P3或P6），尺寸至少16x16，并打印 SVGF_DEMO_COMPLETE。图来自新运行，失败非零。README说明线性域、反馈层、有效范围与最小调用；实现/测试/示例仅C++17及随树源码。
