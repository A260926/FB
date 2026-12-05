# 偏振光路 · Jones 矩阵演示

浏览器里的偏振光路实验台：把线偏振片、半波片与四分之一波片拖进光路，
设置各自轴角，实时查看观察屏强度与电场端点椭圆。输入是已知 Jones 向量的
单色完全偏振光（不模拟非偏振光）。

实现只用原生 JavaScript、Canvas 2D 与 WebGL，不调用任何光学库。

## 快速开始

```bash
node tools/serve.mjs          # 打开 http://127.0.0.1:8080/
# 或直接打开 index.html（ES module 需要通过 http 加载，建议用上面的服务器）
```

`PORT` 环境变量可改端口。页面上方为三组预置光路：

| 预置 | 光路 | 结果 |
| --- | --- | --- |
| 交叉偏振 | P(0°) → P(90°)，水平入射 | I = 0，消光 |
| 圆偏振 | QWP(快轴 45°)，水平入射 | I = 100%，b/a = 1 |
| 元件换序 | HWP(45°) → P(0°) 与 P(0°) → HWP(45°) | I = 0% 与 100% |

## 物理约定

- 光沿 +z，全局轴为 x（水平）/ y（竖直），时间因子 `e^{−iωt}`。
- 轴角 θ 从 +x 逆时针量到快轴（偏振片则量到透光轴）。
- 每个元件先转到自己的轴系作用，再转回全局：
  `J(θ) = R(θ) · D · Rᵀ(θ)`，
  `R(θ) = [[cosθ, −sinθ], [sinθ, cosθ]]`。
- 复振幅严格按光路顺序左乘：`E_n = J_n J_{n−1} … J_1 E_0`。
- 局部矩阵：
  - 线偏振片 `diag(1, 0)`
  - 半波片 `diag(1, −1)`
  - 四分之一波片 `diag(1, e^{−iπ/2})`
- 公共相位 `E → e^{iφ}E` 不改变强度与偏振椭圆。
- 强度比当前光源强度低 `1e-6` 时判为消光；此时椭圆视图保持空白，
  **不会**把浮点残余归一化成亮轨迹。

## 目录

```
index.html              页面
styles.css              页面样式
src/jones.js            Jones 矩阵、传播、Stokes 与椭圆解析（核心）
src/controls.js         状态机与拖放接线
src/ellipse-view.js     显示几何与消光判定（纯函数）
src/ellipse-renderer.js WebGL 椭圆渲染
src/screen-renderer.js  观测屏 Canvas 2D 渲染
src/format.js           显示格式化
tests/                  测试（node --test）
tools/                  预览服务器、逐级核验、DOM id 检查
fixtures/sample.json    原始合成输入
materials.json          原始材料清单
```

## 测试

```bash
node --test tests/        # 88 项
node tests/README.md      # 覆盖说明（或直接查看 tests/README.md）
node tools/verify-presets.mjs
```

物理核心与显示几何都是纯函数，测试不需要浏览器。可选的 DOM 测试
用 jsdom 装载真实页面；未安装 jsdom 时自动跳过。

主要断言：交叉偏振解析强度为零、马吕斯定律、QWP 45° 圆偏振、换序 A/B
结果不同、全局相位 0→350° 扫描下强度与椭圆不变、每一级输出由上一级
输出 × 本级矩阵独立复算、消光时椭圆与屏幕均不产生可见光斑。

## 来源与许可

输入材料（REQUEST.md、fixtures/sample.json、materials.json）为合成材料，
CC0-1.0。示例值只是公开开发约定。
