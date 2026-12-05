# 帆船训练的抢风换舷策略板

给帆船社岸上训练用的**二维课堂推演板**：放置起点、上风目标与岸界，学员设定稳定风向和一条简化极坐标船速表，拖动换舷点，比较两条合法折线的预计时间。**纯原生 JavaScript + SVG，无框架、无外部网络资源，不接实时天气或导航。**

开发请求见 `REQUEST.md`；公开最小输入约定见 `fixtures/sample.json`
（禁航半角 40°、相对风角 20° 判 `invalid-upwind-segment`、换舷损失 8 秒——应用默认值与之一致）。
输入材料检查仍可用 `node tools/check-materials.mjs`。

## 运行

- 直接用浏览器打开 `index.html` 即可（全部为经典脚本，`file://` 下可用；存档走 localStorage，导出走 Blob 下载）。
- 或启动本机静态预览：`node tools/preview.mjs`（默认 `http://127.0.0.1:8080`，可用 `PORT=xxxx` 改端口；仅监听本机）。
- 浏览器自检页：打开 `tests/selftest.html`（或预览地址 `/tests/selftest.html`），与命令行共用同一套用例。
- 页内右上角“🧪 核心自检”弹窗也会运行同一组 14 个用例。

## 测试

```bash
npm test                 # 核心算法用例 + 轻量 DOM 装配冒烟
node tests/run.js        # 仅核心：角度跨零 / 禁航边界 / 插值 / 岸界相切穿越 / 换舷损失 / 正对风
node tests/dom-smoke.js  # 用零依赖 Fake DOM 真实加载 app.js，跑渲染与交互路径
node tests/audit-ids.js  # 审计 app.js 的 DOM ID 与资源引用
node tools/export-basis.mjs   # 生成 examples/ 下“两个方案 + 计算依据”样例产物
```

`tests/cases.js` 是 Node 与浏览器共用的用例集（UMD）。重点覆盖题目要求的三类测试：

1. **角度跨零**：`wrapDeg` 与相对风角在 0°/360° 附近的归一化（如航向 10° 对风来向 350° → +20°；300° 对 350° → −50°），以及风调 350° 后原路线坐标保留、相对角正确重算。
2. **边界相切**：航段穿过岸界线段内部 → `crossing` 非法；恰好经过岸端端点 → `graze-endpoint` 合法但警告；共线重叠 → `overlap` 非法；浮点容差按线段尺度缩放。
3. **换舷损失**：`总时间 = Σ段长/插值船速 + 换舷点数 × 固定损失`，并校验损失置 0 前后差值恰为损失总量。

另有：禁航 ±40° 边界（恰等 40° 临界可航、39.9° 失效）、极坐标线性插值与左右舷同表、
“目标恰在禁航方向时不返回零速直线”（生成器只产出带换舷点、时间为正的折线）、依据 JSON/Markdown 序列化。

## 目录结构

```
index.html              应用页面（参数面板 / SVG 推演板 / 对照 / 候选 / 存档 / 教学材料）
styles.css              全部样式（响应式，无外部依赖）
js/core.js              纯领域核心（UMD，浏览器与 Node 共用）：角度、极坐标插值、
                        线段相交与岸界分类、方案评估、候选生成、抽稀、计算依据
js/app.js               应用层：SVG 渲染、拖拽/手绘编辑、逐段推进播放、对照、
                        候选装入、localStorage 存档、JSON/Markdown 导出、自检弹窗
tests/cases.js          14 组核心用例（UMD，Node/浏览器共用）
tests/run.js            Node 测试入口（含 fixtures/sample.json 一致性校验）
tests/dom-smoke.js      零依赖 Fake DOM 装配冒烟
tests/audit-ids.js      DOM ID / 资源引用审计
tests/selftest.html     浏览器自检页
tools/preview.mjs       本机静态服务器（原输入材料预览路由保留）
tools/check-materials.mjs  输入材料检查
tools/export-basis.mjs 生成 examples/saved-plans-basis.json 与 saved-plans-report.md
examples/               两份默认方案及其逐段计算依据的导出样例
materials.json          任务材料清单
fixtures/sample.json    合成最小输入与公开参考值
```

## 领域约定（课堂模型）

- 世界坐标单位米，x 向东、y 向北；方位角为自正北顺时针的罗盘角。
- `windFromDeg` 是**风的来向**（0°=正北来风）；相对风角 `signedRel = wrap(航向 − 风来向)`，查表用绝对值（0° 正对风，180° 顺风）。
- 相对风角严格小于禁航半角（默认 40°）判不可直航；恰等边界按“临界可航”并提示。
- 船速在学员极坐标表相邻行之间线性插值；左右舷共用同一张表。
- 每个内部换舷点计一次固定换舷损失（默认 8 秒，可调）。
- 岸界是有限线段：穿内部/共线重叠判非法（红虚线 + ✕）；仅接触端点判“擦端点”（琥珀圈 + 警告，几何允许但教学上要求留安全余量）。
- 风变、表变、场景变都**不会修改学员已画的 A/B 路线**；失效航段即时标红，合法候选按新输入重算并可一键装入任一方案。
- 播放按时间轴逐段推进，换舷点处有固定损失的机动停顿；可暂停、步进、拖动时间轴。

本工具仅为二维课堂推演，不接入实时天气、潮汐、导航与碰撞避让，不构成真实航行建议。
