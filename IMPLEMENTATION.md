# 浮雕砖墙 · 视差交点与自遮挡

REQUEST.md 的实现。纯 JavaScript + WebGL2（GLSL ES 3.00），不使用渲染引擎，无第三方运行时依赖。
高度图由 `src/heightfield.js` 程序生成（三皮台阶砖 / 三皮解析斜坡），网格始终是两个三角形，
视差位移完全在片元着色器内完成。

```
node tools/serve.mjs        # http://127.0.0.1:8080
```

## 页面

三块面板并排，共享同一套 uniform：

1. **平面纹理** —— albedo + 平面法线，无位移。
2. **法线贴图** —— 切线空间法线（按 HS 预烘），无位移。
3. **视差 + 自遮挡** —— 观察射线与高度场求交，同一交点用于光照采样和二次遮挡。

控件：观察方位/仰角/距离、灯光方位/仰角、X/Y/Z 非均匀缩放、高度图（台阶/斜坡）、
UV 边界规则（clamp / repeat）、二次遮挡开关、遮挡高亮、主射线步数 / 细化迭代 / 阴影步数。
在 03 面板悬停或点击可冻结像素：显示该像素的主射线行进步数、最终交点、细化统计
（割线步 / 二分步）、UV 是否越界及解析结果、阴影射线起点与遮挡交点，以及从 GPU
逐像素读回的 rgb。下方小图画出射线高度与高度场随步数的关系。

## 关键约定

- **射线参数化**：以对象空间竖直深度 `z` 为参数，
  `uv(z) = uv0 + z · HS · (V.xy / V.z)`，`V` 为对象空间“表面 → 相机”向量。
  从浮雕体顶部 `z=1` 向下步进到基准面 `z=0`，先穿越者即可见交点。
- **同一交点**：二次遮挡的起点严格是主射线交点的 raw UV 与高度，不使用原始 UV。
  着色所用的 albedo / 法线同样取该交点。
- **掠射角**：`V.z` 用 `VIEW_DEPTH_EPS = 1e-4` 做下限，再求比值；细化用被保护的
  深度**差**做割线步，分母小于阈值时改用二分，绝不除以深度本身。步数由
  `uMaxSteps` / `uRefineIters` / `uShadowSteps` 硬性限制。
- **UV 边界**：`resolveUv()` 是唯一入口，两条射线路径的每次采样都经过它；
  clamp 固定到 [0,1]，repeat 取小数部分。纹理 wrap 状态与规则一致。
- **非均匀缩放**：片元中的相机/灯光向量先经 `uWorldToObj = 1/scale` 回到对象空间；
  法线由世界切线 `(sx,0,0)`、`(0,sy,0)` 重建，即对角缩放的逆转置。
  CPU 侧的取样射线使用相同表达式，缩放不改变对象空间方向，因此浮雕不会随镜头游动。

## 参考数据

```
node tools/record-artifacts.mjs   # 重算并写出 artifacts/
node tools/render-panels.mjs      # 三面板 CPU 镜像渲染 -> artifacts/panels-*.png
node --test tests/                # 12 项数值测试
node tools/check-shaders.mjs      # GLSL 静态不变量检查
node tools/check-app.mjs          # 页面元素 id / 模块导入 / 面板结构静态检查
node tools/check-materials.mjs    # 输入材料检查（原样保留）
npm run check                     # 以上全部
```

- `artifacts/ramp-table.{json,csv}`：解析斜坡 `H(u)=0.42u` 的闭式解与逐像素求交
  对照，112 个角度/位置组合，max |Δu| ≈ 7e-11，max |Δz| ≈ 4e-10。
- `artifacts/occlusion-map.{json,png}`：96×96 台阶自遮挡图（CPU 求交器生成）。
  白 = 可见，深 = 自遮挡，中灰 = 未命中/界外。
- `artifacts/panels-*.png`：由 `src/cpu-render.js`（片元着色器的 CPU 镜像）渲染的
  三面板验证图，用于在无 WebGL 环境下检查几何与着色。

## 文件

```
index.html, styles.css, app.js      页面、控件、冻结像素检查
src/glsl.js                         GLSL ES 3.00 顶点/片元着色器
src/gl.js                           WebGL2 上下文、纹理、面板/单像素绘制
src/parallax.js                     CPU 求交器（与着色器逐行对应）
src/heightfield.js                  程序高度图、albedo/法线贴图、纹理采样器
src/analytic-ramp.js                线性斜坡闭式解
src/artifacts.js                    参考数据生成（斜坡表、遮挡图）
src/scene.js                        场景默认值与相机/灯光向量
src/math.js, src/png.js, src/cpu-render.js
tests/pipeline.test.mjs             数值与静态不变量测试
```

浏览器内检查需要真实 GPU；本环境无法启动图形浏览器，因此 GPU 路径通过
`tools/check-shaders.mjs` 的静态不变量检查与 CPU 镜像渲染间接验证。
