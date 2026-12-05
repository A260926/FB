# 笔锋课堂 · 平板手写练习页

面向书法班的平板浏览器手写练习页：逐笔保留**原始轨迹、压力、倾角和时间**，
并叠加一层可开关的平滑笔迹，帮助看清起笔、行笔、收笔的笔锋变化。
纯原生 JavaScript + Canvas + localStorage，**无机器学习、无在线手写服务、无第三方运行时依赖**。

输入材料（`REQUEST.md`、`fixtures/sample.json`、`materials.json`）为 CC0-1.0 公开素材，保持不变。

## 运行

```bash
npm run serve        # 启动本地静态服务器 http://127.0.0.1:8080 （PORT 可改端口）
# 或：node tools/preview.mjs
```

用平板/桌面浏览器打开 `http://127.0.0.1:8080/`。ES Module 需要经 HTTP 访问（不要直接 file:// 打开）。

> 沙箱环境若禁止绑定本地端口（`listen EPERM`），请在本机终端自行运行 `npm run serve`；
> 允许本地绑定后也可在沙箱设置 `sandbox.network.allowLocalBinding: true`。

## 测试与检查

```bash
npm test             # node:test 全套 34 项测试（零依赖）
npm run check        # 材料检查 + 页面结构/ID/模块导入/夹具一致性检查
node tools/check-materials.mjs
node tools/check-page.mjs
```

测试对应需求中的三个重点场景：

- `test/transform.test.mjs` — **旋转前后落点**：0/90/180/270° 与任意角、缩放/平移的
  screen↔paper 闭合往返；90° 旋转的具体落点数值；已存笔迹在旋转中数据不变；
  **倾角笔刷朝向**随同一逆旋转换算（如屏幕帧 `tiltY=45°` 在 90° 视图下变到纸面 `(sin45°, 0)`）。
- `test/strokes.test.mjs` + `test/gesture.test.mjs` — **笔段分割**：抬笔切段、平滑不跨段、
  快速撤销一次只移除最后一个完整笔段且不动进行中笔画、捕获丢失标记 `interrupted` 且
  重连移动不补长线、双指捏合缩放期间的移动不进入任何笔画（含端到端接线模拟）。
- `test/sampling.test.mjs` — **缺失压力插值**：公开夹具 `t=5 → 0.5`；压力/倾角轨道按时间
  线性插值；主事件与 `getCoalescedEvents()` 合并采样按时间对齐；重复时间戳合并且
  `safeDivide` 保证不产生零除/NaN。
- `test/replay.test.mjs` — 内置脚本 `fixtures/replay-events.json` 的编译结果：
  3 笔 / 13 样本、样本数 `[7,4,2]`、压力参考值（t=20 → 2/3，t=30 → 8/15）、
  中断段远处点 900 未入库、逐样本游标截断、90° 重编译落点换算。
- `test/render.test.mjs` — 用 Canvas 上下文替身跑通全部旋转/开关/游标组合的渲染管线。

## 目录结构

```
index.html                  页面结构（工具栏、画布、笔段列表、回放面板）
styles.css                  平板优先的响应式样式
src/app.mjs                 DOM/Pointer Events/控件/localStorage 接线
src/core/
  transform.mjs             纸面↔屏幕变换、旋转矩阵、倾角→纸面笔刷向量
  sampling.mjs              合并采样展开、时间对齐、轨道插值、零除防护
  ingest.mjs                屏幕观测→纸面坐标 + 固定压力模式
  strokes.mjs               StrokeBuilder/StrokeStore：分段、定稿、中断、撤销
  smooth.mjs                单笔向心 Catmull-Rom 平滑 + 压力/倾角笔宽模型
  render.mjs                Canvas 渲染：米字格、压力笔带、平滑叠加、倾角标记
  gesture.mjs               单指绘制 / 双指缩放扭转闸门
  replay.mjs                脚本编译、逐样本游标播放器
  storage.mjs               localStorage 读写（失败降级内存）
fixtures/
  sample.json                公开最小插值夹具（t=5 期望压力 0.5）
  replay-events.json         可重放笔事件脚本（错时压力/合并采样/重复时间戳/中断）
test/*.test.mjs             node:test 测试
tools/
  check-materials.mjs        原始材料检查（任务自带）
  check-page.mjs            页面 id/资源/模块导入/夹具一致性检查
  preview.mjs               仅监听 127.0.0.1 的静态服务器
```

## 坐标与旋转约定

- **纸面坐标（paper）** 是唯一持久化坐标系（默认 1000×720）。每笔在落笔时捕获当时的
  视图快照，PointerEvent 落点经 `screenToPaper` 入库；旋转/缩放视图只改变显示变换，
  不改写任何已存笔迹。
- 视图变换：`screen = viewCenter + scale · M(θ) · (paper − paperCenter)`，
  其中 `M(θ)` 与 `ctx.rotate(θ)` 同矩阵（y 向下，正角视觉顺时针），
  90° 时纸面右边转到屏幕下边；逆变换用 `M(−θ)`。
- 倾角 `tiltX/tiltY` 是设备相对屏幕坐标轴报告的笔轴倾角；先映射为屏幕平面倾侧向量
  `(sin tiltX, sin tiltY)`，再用 `M(−θ)` 换到纸面帧，渲染时在纸面坐标系画朝向椭圆/方向线，
  随画布旋转自动回到正确屏幕朝向。

## 采样与笔段规则

1. 每个 PointerEvent 与其 `getCoalescedEvents()` 展开为带时间戳的原始观测；
   压力、倾角各自构成时间轨道，位置样本在其时间戳上查轨道做线性插值
   （端点钳制，同时间戳先合并），样本带 `pKind/pInterpolated` 来源标记。
2. `pointerdown` 开新段；`pointerup` 定稿为 `complete`；`pointercancel` 与
   `lostpointercapture`（且仍有未完成段）定稿为 `interrupted` 并附原因。
   定稿后旧 pointerId 的移动全部丢弃，不会把重连移动补成长线。
3. 平滑只在单段样本内计算（向心 Catmull-Rom，加密点线性跟随压力/倾角/时间），
   抬笔后的下一笔绝不跨段。
4. 撤销每次弹出栈顶**一个已定稿笔段**的全部样本，不影响正在书写的 active 段；
   快捷键 Ctrl/⌘+Z。
5. 第二根指针落下即进入手势模式并提交当前段；双指捏合只调整视图 zoom/旋转/平移，
   手势期间（含原绘制指针）的移动不产生样本；所有指针抬起后才回到空闲。
   Canvas 设 `touch-action: none` 并阻止默认触摸行为。
6. 鼠标默认使用设备报告压力（按下时通常为 0.5）；工具栏可切到**固定压力**并调数值，
   适合没有压感的鼠标。

## 回放面板

点“载入并重放内置笔事件”（打开页面也会自动载入）：

- 播放/暂停、首/末样本、上/下一样本、0.5–4× 速度、进度条拖动；
- 13 个样本逐行列出（时间、纸面坐标、压力、插值标记），点击任一行即跳转并在
  回放画布高亮当前样本；读数面板显示当前样本的插值来源与换算后的纸面笔刷朝向角；
- 旋转下拉可按 0/90/180/270° 用同一批屏幕事件重新编译，直观对照旋转前后落点。

## 数据

- 自动保存到 `localStorage` 键 `bifeng-practice:v1`（笔段含 `raw` 原始观测与
  `samples` 对齐样本，以及设置/视图）；写入失败（隐私模式/配额）降级为内存并在状态栏提示。
- 顶栏“导出 JSON”可下载全部笔段；“导入”可读回该 JSON；“清空”需确认。
