# 裸眼立体屏原理演示器

用 **JavaScript + 原生 WebGL（WebGL1，无第三方库、无专有硬件）** 演示柱状透镜（lenticular）裸眼立体屏的完整原理链路：

```
横向相机阵列（共享会聚平面 · 离轴投影）
        │  每个视点渲染一次
        ▼
   quilt 拼贴纹理（行列布局 + 视点顺序，空格受保护）
        │  透镜片元着色器按物理子像素采样
        ▼
 模拟屏幕输出（先换算物理面板坐标 → 透镜相位选视点 → RGB 子像素通道路由）
```

## 运行

```bash
node tools/preview.mjs          # 默认 http://127.0.0.1:8080，仅绑定本机回环
PORT=8090 node tools/preview.mjs
```

打开后：

| 页面 | 用途 |
| --- | --- |
| `index.html` | 主演示器：透镜输出 / 单视点检查 / quilt 总览 / 视点编号诊断图 |
| `calibration.html` | 六视点、九视点校准材料（实时诊断图 + fixtures 参考数据表） |
| `selfcheck.html` | 浏览器内**真 WebGL 像素级自检**，readPixels 与领域模型逐通道比对 |

## 测试

```bash
npm test                 # node --test test/，33 项，无需浏览器/GPU
npm run gen:calibration  # 由领域模块重新生成 fixtures 校准参考值
npm run check:materials  # 原始输入材料可读性检查
```

- `test/domain.test.js`：离轴投影、会聚一致性、quilt 布局/空格、坐标旋转、透镜选择、子像素、fixtures 复核。
- `test/shader-parity.test.js`：用 JS 严格镜像 GLSL（含 GLSL `mod` 负数语义），逐像素逐子像素证明着色器与领域公式等价；并对着色器源码做结构守卫。
- `test/renderer.test.js` + `test/gl-mock.js`：录制式 WebGL mock，验证视口/图块映射、清屏保护、uniform 打包、FBO 生命周期等 CPU 侧行为。
- 像素级正确性（真实光栅化、纹理上传、FBO）由 `selfcheck.html` 在浏览器中覆盖。

> 本环境的沙箱禁止本地端口绑定，也无法安装需要本地编译的无头 WebGL（`gl` 包要从 github 拉头文件被拦），因此 GPU 路径以浏览器自检页形式提供，在能打开页面的机器上直接运行即可。

## 关键设计：三类配置严格分离

请求中要求分清的配置在状态结构、UI 分组和着色器 uniform 三个层面都是独立的：

1. **Quilt 布局（A 区）**：`columns` / `rows` / 视点写入顺序 `viewOrder`（row-major、column-major、snake-row）。只决定“视点编号 → 图块序号”，与物理采样无关。
2. **透镜与子像素（B 区）**：透镜节距 `pitch`、斜率 `slope`、中心相位 `centerPhase`、物理子像素次序 `subpixelOrder`（RGB/BGR/RGBW/BGGR）。子像素次序**只做颜色通道路由，不参与相位计算**。
3. **显示方向（C 区）**：`rotation`（0/90/180/270）。旋转发生在“显示像素 → 物理面板坐标”的换算阶段（`toPanelCoords`），**之后**才做透镜选视点，而不是把成品图旋转。

### 视点数不能整除图块数

以六视点 / 4×2 为例，图块 6、7 为空格：

- quilt FBO 在绘制任何视点前**整体清屏**，所有纹素（含空格）都是已初始化的确定颜色，杜绝读到未初始化纹理；
- 渲染循环只遍历有效视点，空格从不获得视口、从不写入；
- 选视点由 `floor(phase) mod N` 保证落在 `[0,N)`，`tileOfView` 只映射到有效图块；着色器另用品红作为非法/空格的兜底报警色。

## 离轴投影与零垂直视差

所有相机光轴互相平行、仅沿 X 平移（`buildCameraArray`），通过平移投影裁剪面（`offAxisProjection` 的 frustum shift）让平面 `z = -convergenceDepth` 成为共享会聚面：

- 会聚平面上的世界点在**全部视点投影到同一 NDC**（单测逐点断言，容差 1e-7）；
- 平面之外只有**水平**视差，y 坐标跨视点完全相同——因为相机不做 `lookAt` 旋转，所以不会引入垂直视差；
- 前景（暖色块）呈交叉视差、背景（冷色块）呈发散视差，地面网格与黄色圆环十字用于肉眼核对。

## 目录

```
src/domain/  纯数学（无 DOM/GL 依赖，可独立 Node 测试）
  lenticular.js  相机阵列/离轴投影、quilt 布局、面板旋转、透镜选视点、子像素
  scene.js       程序化立体场景（会聚面标记 + 前/背景物体 + 地面网格）
  presets.js     六/九视点校准预设与配置枚举
src/gl/
  shaders.js     全部 GLSL（透镜公式与 domain 逐行对应）
  renderer.js    quilt FBO、逐视点渲染、诊断编号纹理、透镜输出通道
tools/         校准生成器、静态预览服务器、材料检查
fixtures/      六/九视点校准参考值（含投影一致、边缘采样、旋转采样表）
```

## 校准材料覆盖的三类测试

`fixtures/calibration-{6view,9view}.json` 由 `tools/gen-calibration.mjs` 生成：

1. **会聚平面投影一致**：平面上多点的逐视点 NDC，及平面外对照点（无垂直视差 + 有水平视差）；
2. **图块边缘采样**：每个图块的 UV 矩形与半纹素内缩后的安全采样区间，空格显式标注；
3. **屏幕旋转**：固定显示像素在四个方向下的物理面板坐标、所选视点与首子像素通道，外加中间扫描线的视点周期序列。

诊断图（演示器与校准页）给每个有效图块标注视点编号与图块号、空格填品红，任何采样/排列错位都能直接看出来。

## 许可

CC0-1.0（与输入材料一致）。
