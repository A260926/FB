# 单目等距柱状投影采样接口（Projection sampling）

本目录与 `include/nestegg/nestegg.h` / `src/nestegg.c` 中新增的接口，为沉浸式播放器
提供一套**CPU 与着色器路径共用**的、基于轨道元数据的采样坐标准备逻辑。

范围严格限定：

- `ProjectionType = 1`（Equirectangular，RFC 9559 Projection）；
- 单目（`StereoMode = 0`）；左右/上下立体布局返回 `NESTEGG_PROJECTION_E_UNSUPPORTED`；
- `ProjectionPrivate` 采用 RFC 9559 对 version 0 equi 载荷的解释：
  **4 字节全零的 version/flags 前缀**，随后是 4 个大端无符号 0.32 定点比例，
  顺序为 **top、bottom、left、right**（每个比例 = `uint32 / 2^32`），
  载荷总长恰好 20 字节，不含 EBML id/size，也不含 Google box 的长度/类型字段。
  Google Spherical Video V2 只提供本地 equi 二进制裁剪载荷定义，这里按任务约定
  直接解释这四个比例。
- 每一对比例之和必须严格小于 1：即 `raw_top + raw_bottom < 2^32` 且
  `raw_left + raw_right < 2^32`（等号表示覆盖为空，按非法裁剪拒绝）。
- 按 RFC 9559 §5.1.4.1.28.42–46 的要素约束，等距柱状轨必须带 `ProjectionPrivate`；
  缺失时轨道构造返回 `NESTEGG_PROJECTION_E_MISSING_PRIVATE`。姿态三要素缺省为 0。

矩形（type 0，例如 `test/media/projection.webm` 的 638×480、roll=-90 轨道）、
cubemap、mesh、未知投影类型、立体轨、非视频轨均不进入本接口；
既有 `nestegg_track_video_params()` 与矩形/音频轨行为保持不变。

## 接口

```c
#include "nestegg/nestegg.h"

/* 1) 从轨道建立独立的值描述符（复制全部元数据，不含任何指向 nestegg 上下文的指针）。
      之后 nestegg_destroy() 或任意 seek/读包都不影响该描述符。 */
int nestegg_track_projection(nestegg *context, unsigned int track,
                             nestegg_projection *projection);

/* 2) 直接用显式元数据构造同一描述符（测试、CPU/着色器宿主、无 demuxer 场景）。
      private_data/private_length 为原始 ProjectionPrivate 载荷。 */
int nestegg_projection_init(nestegg_projection *projection,
                            unsigned int width, unsigned int height,
                            unsigned int pixel_crop_top,
                            unsigned int pixel_crop_bottom,
                            unsigned int pixel_crop_left,
                            unsigned int pixel_crop_right,
                            double pose_yaw_deg,
                            double pose_pitch_deg,
                            double pose_roll_deg,
                            unsigned char const *private_data,
                            size_t private_length);

/* 3) 世界朝向向量 -> 归一化存储纹理坐标 + 覆盖状态。
      向量分量依次为 (right, up, forward)：
        forward 指向“未旋转图像”的中心，up 指向图像顶边，right 指向图像右侧。
      向量只需给出方向：内部归一化；必须有限且非零。 */
int nestegg_projection_sample(nestegg_projection const *projection,
                              double right, double up, double forward,
                              nestegg_projection_sample_result *sample);

/* 数组形式：direction[0]=right, [1]=up, [2]=forward。 */
int nestegg_projection_sample_direction(nestegg_projection const *projection,
                                        double const direction[3],
                                        nestegg_projection_sample_result *sample);
```

返回状态（构造与采样共用同一套可区分码）：

| 状态 | 含义 |
|---|---|
| `NESTEGG_PROJECTION_OK (0)` | 成功；采样是否落在素材覆盖内看 `sample->covered` |
| `NESTEGG_PROJECTION_E_ARGUMENT (1)` | 空指针、描述符未初始化、向量非有限或全零、尺寸为 0 |
| `NESTEGG_PROJECTION_E_TRACK (2)` | 轨道不存在或不是视频轨 |
| `NESTEGG_PROJECTION_E_UNSUPPORTED (3)` | 非单目等距柱状布局（矩形/cubemap/mesh/立体/未知） |
| `NESTEGG_PROJECTION_E_MISSING_PRIVATE (4)` | 等距柱状轨缺少必须的 ProjectionPrivate |
| `NESTEGG_PROJECTION_E_INVALID_PRIVATE (5)` | 载荷为空、长度不是 20、version/flags 前缀非零 |
| `NESTEGG_PROJECTION_E_INVALID_CROP (6)` | 球面成对比例和 ≥ 1，或 PixelCrop 使可见矩形为空/越界 |
| `NESTEGG_PROJECTION_E_INVALID_METADATA (7)` | 姿态角非有限值 |

`nestegg_projection_sample_result`：

```c
typedef struct {
  double u;          /* 存储纹理归一化列坐标：0=存储光栅左缘，1=右缘 */
  double v;          /* 存储纹理归一化行坐标：0=第一行（顶部），1=底部 */
  int    covered;    /* 方向是否落在素材球面覆盖内 */
  int    boundary;   /* 是否恰在（1e-12 容差内）球面裁剪边上 */
} nestegg_projection_sample_result;
```

`nestegg_projection` 是纯 POD，除姿态角、四个球面裁剪比例、光栅尺寸与
PixelCrop 像素值外，还预存了派生的可见矩形 `visible_x/y/width/height`，
着色器路径可直接上传这些字段，按本文末“着色器等价公式”在 GLSL 中复算。

## 坐标与数学约定

### 1. 基架与姿态符号

调用方向量位于**未旋转图像帧** `(R, U, F)`：`R` 朝图像右、`U` 朝图像顶、
`F` 朝未旋转图像中心。该三元组按坐标分量代入标准右手矩阵时是左手系，
实现内部转到右手帧 `m = (R, U, -F)`（即 `+Z` 朝观察者/后方）再做旋转。

姿态符号按题述与 RFC/ nestegg 头注释：

- 正 yaw：绕上轴 `U` **顺时针**（从 `+U` 端看向原点）；
- 正 pitch：绕右轴 `R` **逆时针**（从 `+R` 端看向原点）；
- 正 roll：绕前轴 `F` **逆时针**（从 `+F` 端看向原点）。

标准 yaw→pitch→roll 顺序对应（列向量、右手矩阵）元数据姿态链
`Q = Ry(-yaw) · Rx(+pitch) · Rz(-roll)`
（roll 轴 `F` 在右手帧中是 `-Z`，故其矩阵因子为 `Rz(-roll)`）。
把调用方世界射线**映射回源轨投影**时施加逆链：

```
s = Q^-1 · w = Rz(+roll) · Rx(-pitch) · Ry(+yaw) · w_m
```

即代码中依次执行 `Ry(+yaw)`、`Rx(-pitch)`、`Rz(+roll)`，最后把第三分量
翻回 `F` 约定。单元测试锁定了符号：零裁剪下 `yaw=+90°` 时正前射线采到
源轨 `u=0.25`（图像左侧）；`pitch=+90°` 时正前射线采到 `v=1`（底边）；
`roll=+90°` 不改变正前中心射线 `(0.5, 0.5)`。

### 2. 完整等距柱状反投影

源方向 `s=(sR,sU,sF)`（重新归一化）：

```
lat = asin(clamp(sU, -1, 1))          /* 纬度 φ，+ 为北/图像顶 */
lon = atan2(sR, sF)                    /* 经度 λ，0 在图像中心，+ 朝右 */
u_full = lon / (2π) + 0.5              /* 完整投影坐标，左→右 */
v_full = 0.5 - lat / π                 /* 完整投影坐标，顶→底 */
```

基轴校验：正前 `(0,0,1) → (u,v)=(0.5,0.5)`；正右 `(1,0,0) → (0.75,0.5)`；
正左 `(-1,0,0) → (0.25,0.5)`；正上 `(0,1,0) → (0.5,0)`；
正下 `(0,-1,0) → (0.5,1)`。

**极点约定**：`|sU| ≥ 1-1e-12` 时经度退化，实现固定取 `u_full = 0.5`
（中心列），`v` 恰为 0（北极/顶边）或 1（南极/底边），并置 `boundary=1`。

**经度缝约定（半开区间）**：完整水平覆盖（`crop_left == crop_right == 0`）时，
经度按半开 `[0,1)` 处理：`λ=±180°` 的缝方向归一化为 `u=0`（左缘），
调用方采样器应在 u 轴使用 repeat/wrap，使 `u≈0` 与 `u≈1` 两缝列互为相邻。
演示中 scroll=180° 正对缝的视角呈现连续的红→橙过渡，无断裂。

### 3. 两级裁剪映射（球面裁剪与 PixelCrop 分别处理）

设球面比例为 `(t,b,l,r)`，PixelCrop 为像素 `(pt,pb,pl,pr)`，存储光栅
`W×H`，可见矩形 `x0=pl, y0=pt, vw=W-pl-pr, vh=H-pt-pb`。

第一级——完整投影坐标 → 经纬裁剪后的 `[0,1]`：

```
u_lo = l,  u_hi = 1 - r,  u_crop = (u_full - u_lo) / (u_hi - u_lo)
v_lo = t,  v_hi = 1 - b,  v_crop = (v_full - v_lo) / (v_hi - v_lo)
covered = (u_full ∈ [u_lo,u_hi]) && (v_full ∈ [v_lo,v_hi])
```

- 裁剪区间是**不环绕**的单区间。只要水平任一侧被裁（`l>0` 或 `r>0`），
  就不做 `fract`/取模环绕，缝彼端不会被当成相邻有效像素；
  对缝方向 `u≈0/1` 的双表示做了一致性处理：仅当某裁剪边恰好与缝端重合
  （`l==0` 或 `r==0`）时该缝方向才算覆盖并映射到对应边。
- 覆盖边按闭区间判定（容差 `1e-12` 归一化单位）：恰在裁剪边上的射线
  `covered=1`、`boundary=1`，坐标钳到 `0/1`。未覆盖射线仍返回外推坐标
  （可能落在 `[0,1]` 外），供调试/着色器决定丢弃或填背景。

第二级——裁剪域 `[0,1]` → PixelCrop 可见像素矩形 → 归一化存储坐标：

```
u_tex = (x0 + u_crop * vw) / W
v_tex = (y0 + v_crop * vh) / H
```

因此覆盖射线的 `(u,v)` 必落在 PixelCrop 可见矩形的归一化跨度内；
PixelCrop 裁掉的填充像素永远不会被返回坐标命中。两级裁剪相互独立、
可叠加（演示场景 04 即 `t=1/8, b=1/16, l=1/4, r=1/16` +
`left=4,right=6` 像素裁剪 + `(33°,-12°,18°)` 三姿态）。

### 4. 存储坐标原点与着色器共用

返回的 `(u,v)` 是**光栅/CPU 约定**：`u=0` 为存储纹理左缘、`v=0` 为第一行
（解码输出的顶部行），与 CPU 按 `data[row*W+col]` 取样一致。
使用 bottom-left UV 的 GL 着色器取 `uv_gl = vec2(u, 1.0 - v)`。
着色器路径从 `nestegg_projection` 的 POD 字段复算同一流水线即可
（旋转可预计算为矩阵上传）；C 函数是这份公式的权威参考实现，
`task_support/projection_visualize.py` 用独立 Python 实现对演示的
48 行射线结果逐行交叉校验（`CROSSCHECK_OK`）。

## 构建与验证

```bash
# 基线探针（任务自带，必须保持通过）：构造含 ProjectionPrivate 的合成 WebM，
# 校验既有参数解析；输出 N3028_BASELINE_OK
bash task_support/baseline.sh

# 新增：148 条断言的 C 单元测试（轨道路径/状态码/数值约定/生命周期/真实 fixture）
cc -std=c99 -O2 -Wall -Wextra -Iinclude src/nestegg.c \
   task_support/projection_check.c -lm -o .task-build/projection_check
.task-build/projection_check          # PROJECTION_CHECK_OK (148 assertions)

# 新增：彩色经纬格可视化演示 + PPM→PNG/联系表 + 独立参考交叉校验
bash task_support/run_projection_checks.sh
# 产物在 .task-build/projection-demo/：
#   contact_sheet.png        四场景联系表（网格+射线标记+视口+颜色块+图例）
#   grid_<scenario>.ppm/png  带经纬线、裁剪框和射线标记的存储网格
#   view_<scenario>*.ppm/png 射线追踪的播放器视口（含 140° 广角覆盖mask）
#   rays.tsv                 48 条射线的输入向量/UV/覆盖/采样 RGB
#   scenarios.tsv            各场景元数据
#   demo_report.md           人读射线-颜色表
```

`projection_check` 另在 ASan/UBSan 下构建运行通过
（`-fsanitize=address,undefined`，148 断言全过）。

## 演示覆盖的四种情形

联系表 `.task-build/projection-demo/contact_sheet.png`：

1. **`01_full360` 完整 360°**：240×120 彩色经纬格、无裁剪无姿态；
   12 条命名射线采到的颜色与经度色相一一对应（front 青 `rgb(68,240,242)`、
   right 紫 `rgb(157,68,242)`、left 绿 `rgb(153,242,68)`、
   back-seam 红 `rgb(242,70,68)`）；scroll=180° 正对缝的视口
   （`view_01_full360_scroll180.png`）显示缝两侧红→橙/品红连续。
2. **`02_partial` 只剩局部视野**：四周 0.25 球面裁剪 → 覆盖经度
   `[-90°,+90°]`、纬度 `[-45°,+45°]`；right/left/lat±45 恰在裁剪边
   （`boundary=1`，分别采到裁剪域边缘色）；up-pole/down-pole/back-seam/
   lat+60/lon-120 为 `OUTSIDE`（联系表中洋红色块，视口广角图
   `view_02_partial_scroll0_fov140.png` 中深色区域即无素材方向）。
3. **`03_pose3` 三姿态同时非零**：yaw=33、pitch=-12、roll=18、全球面；
   同一组射线的 UV 按逆姿态链重映射（front → `(0.4031,0.5008)`，
   采到 `rgb(68,242,139)` 绿色系），网格上的射线标记随姿态移位，
   视口中地平线因 roll 倾斜、色相分布随 yaw 滚动。
4. **`04_stacked` 像素裁剪 + 空间裁剪叠加 + 三姿态**：与任务基线探针相同的
   元数据（320×192，PixelCrop L=4/R=6，球面比例 1/8、1/16、1/4、1/16，
   姿态 33/-12/18）。描述符经合成 WebM 的 `nestegg_track_projection`
   建立后**立即销毁 reader** 再采样；`grid_04_stacked.png` 可见黄色
   PixelCrop 框与右侧深色填充条，网格内容按球面窗口重映射进可见矩形；
   left/up 射线在叠加裁剪+姿态后 `OUTSIDE`，其余射线坐标与
   `projection_check` 中锁定的参考值一致。

## 实现位置

- `include/nestegg/nestegg.h`：新增枚举/结构体/三个公共函数与完整约定文档；
- `src/nestegg.c`：
  - 新增 `ID_PROJECTION_PRIVATE (0x7672)` 与 `struct projection.projection_private`
    二进制字段及 EBML 描述符（旧文件中该元素原本被跳过，现在入库）；
  - 文件末尾新增投影解码、描述符构造、旋转链与两级映射的实现
    （全部以 `nestegg_` 前缀导出，符合库符号正则）；
- `task_support/projection_check.c`：单元测试（复用 `test/indexing.c` 的
  EBML buffer 工具与 `test/dump.c` 的 stdio IO）；
- `task_support/projection_demo.c` / `projection_visualize.py` /
  `run_projection_checks.sh`：可视化演示与一键验证。
