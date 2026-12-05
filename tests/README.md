# 测试说明

所有测试均为原生 `node:test`，不依赖光学库。物理核心（`src/jones.js`）与
显示几何（`src/ellipse-view.js`）是纯函数，所以绝大多数断言不需要浏览器。

## 运行

```bash
# 全部测试（87 项）
node --test tests/

# 只跑物理/显示，不跑 DOM
node --test tests/jones.test.mjs tests/stages.test.mjs tests/ellipse-view.test.mjs \
  tests/controls.test.mjs tests/format.test.mjs tests/renderer.test.mjs \
  tests/screen-renderer.test.mjs

# 可选：DOM 层测试需要 jsdom（未安装时这些用例自动跳过）
npm install --no-save jsdom
node --test tests/dom.test.mjs
```

> `tests/dom.test.mjs` 在找不到 `jsdom` 时会以 `test.skip` 注册，因此
> `node --test tests/` 在没有额外安装依赖的环境里也能全绿。

辅助脚本：

```bash
node tools/verify-presets.mjs   # 打印三组预设的逐级复振幅
node tools/check-dom-ids.mjs    # 检查 app.js 引用的 #id 与 index.html 一致
node tools/serve.mjs            # 本地预览（默认 127.0.0.1:8080，PORT 可改）
```

## 覆盖面

| 文件 | 关注点 |
| --- | --- |
| `tests/jones.test.mjs` | 复数/矩阵代数、`J(θ)=R(θ)DRᵀ(θ)`、非交换性、马吕斯定律、Stokes 与椭圆参数、预设结果 |
| `tests/stages.test.mjs` | 逐级复振幅链（每一级都由上一级输出独立复算）、全局相位扫描、换序差异 |
| `tests/ellipse-view.test.mjs` | 椭圆按 I₀ 标定、振幅线性收缩、消光/近消光不归一化、屏幕亮度 |
| `tests/controls.test.mjs` | 完全由状态驱动：拖放位置、改角、换序、切类型、不可变快照 |
| `tests/renderer.test.mjs` | 假 WebGL 上下文：绘制契约、`uEmpty` 保护、无 GL 时降级 |
| `tests/screen-renderer.test.mjs` | 消光时屏幕不创建任何光斑渐变 |
| `tests/format.test.mjs` | 浮点噪声归零、复数/角度/百分比格式 |
| `tests/dom.test.mjs` | jsdom 装载真实页面：初始化、预设、滑块、表格、检查器 |

## 关键断言

- **解析强度**：0°/90° 偏振片串联对水平光给出 I≈0；单片偏振片对已知
  Jones 向量给出马吕斯定律结果；QWP 45° 给出 100% 且 b/a = 1。
- **全局相位不变性**：对三组预设及两种换序，相位从 0° 扫到 350°，
  强度、半长轴/半短轴、取向与手性均不变；对照组证明复振幅确实改变。
- **每级输出**：`propagate` 返回的每一级输出都能被“上一级输出 × 本级矩阵”
  独立复算，且累计矩阵等于严格左乘的 `J_n…J_1`。
- **消光显示**：`isExtinct(I, I₀)` 以光源强度为参考；进入消光后
  `buildEllipseView` 返回 `visible=false`、像素尺寸为 0，着色器收到
  `uEmpty=1` 时直接输出透明；屏幕渲染不产生任何光斑。
