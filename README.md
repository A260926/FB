# 绳结穿越次序教学编辑器

给户外绳结课用的二维教学编辑器：老师用一根或两根**有方向的绳子**画出结形，在每个交叉处显式指定上穿/下穿；学生沿绳逐段查看穿越顺序、逐步播放讲解。**仅用于教学示意，不评价现实承载安全。**

零依赖、原生 JavaScript（ES Module）+ 内联 SVG，无构建步骤。

## 运行

```bash
node tools/serve.mjs        # http://127.0.0.1:8080/app/ （PORT 可改端口）
npm test                    # 26 个 node:test 测试
node tools/build-examples.mjs   # 重新生成 app/examples 下的两个讲解
node tools/check-materials.mjs  # 原始输入材料检查
```

> 当前沙箱若禁止本地端口绑定（`listen EPERM`），请在本机直接运行上面的 serve 命令；应用本身是纯静态文件，也可用任何静态服务器指向本目录。

## 领域规则如何落地

- **普通拖动不改上下关系**：拖动只改节点坐标；松手后重算几何，交叉按「绳股相同 + 距离最近」重新认领稳定 id，已确认的上穿股原样恢复（`model.mjs: normalize`）。测试 `普通拖动整理版面…` 与 `公开 fixture 的 dragOnly 约定` 锁定该行为。
- **交叉同时属于两段绳、有稳定身份**：每个 crossing 含两个 member（自交叉时同属一根绳的两个绳段），记录所在边与参数 `t`。插入节点（绳段分裂）/删除节点（绳段合并）后，按子边关系恢复上穿侧，沿绳次序由 `(edgeIndex, t)` 排序保持。
- **上穿→下穿必须显式**：检查器里的「翻转」按钮派发 `flipCrossing`，历史行显示「翻转交叉 xN：上穿 ⇄ 下穿」；对待确认点翻转会被拒绝。
- **新交叉先待确认**：几何检测到的新交点一律 `pending`（橙色菱形），不进入穿越词的 O/U，只显示 `?`；老师显式裁决后才变 `confirmed`。
- **封闭绳环 vs 开口绳**：绳环可「选阅读起点」（任意节点），穿越词随之旋转且 `cyclicEquivalent` 判定循环等价；开口绳保留两个真实绳头方块，调用 `setOrigin` 会抛错。
- **几何消失的已确认交叉**：不静默删除，标记为悬空（红色三角）并保留在讲解里，老师显式移除才消失。

## 文件结构

```
app/
  index.html, styles.css      页面与样式
  js/geometry.mjs             线段相交（只管几何，不含上下关系）
  js/model.mjs                纯逻辑模型：交叉身份、normalize、穿越词、动作 reducer
  js/history.mjs              撤销/重做、播放游标、讲解序列化与逐步重放
  js/render.mjs               SVG 渲染（下穿断口、待确认/悬空标记、方向箭头）
  js/app.mjs                  界面控制器（指针交互、检查器、播放、存取）
  examples/                   随包讲解：单绳环、双绳连接（knot-lesson/v1）
tests/                        node:test：模型、历史重放、渲染冒烟、静态接线
tools/                        静态服务器、示例生成器、原始材料检查
```

## 讲解文件格式（knot-lesson/v1）

`{ format, meta, base, steps[] }`：`base` 是初始模型快照，`steps` 是带中文标签的动作序列。重放时从 `base` 逐个 `applyAction`，因此**每一次上穿决定都能按帧恢复**（见 `history.replayFrames` 与测试「保存的讲解可逐步重放」）。

## 操作速查

- 拖动白色节点：整理版面（一条历史记录，不产生上下关系变化）；拖动中实时预览新交点。
- 双击绳段：插入节点（分裂绳段）。
- 点交叉标记：检查器中裁决待确认点、翻转已确认点、移除悬空记录。
- 「选阅读起点」后点绳环节点：更换循环起点。
- 播放栏 / 历史行：回到任意步骤；播放中禁止编辑。
- 快捷键：Ctrl/⌘+Z 撤销，Ctrl/⌘+Shift+Z（或 Ctrl+Y）重做，Esc 取消选择。

## 输入材料

`fixtures/sample.json`、`materials.json`、`REQUEST.md` 为公开开发输入（CC0-1.0），根目录 `index.html` 与 `tools/preview.mjs` 是原始材料预览页，与本应用互不影响。
