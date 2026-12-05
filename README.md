# 斗拱装配讲解器（古建社团教学用）

用 **JavaScript + 原生 WebGL** 实现的斗拱逐件装配/拆卸讲解器：浏览器里把十二件以内的合成斗拱构件一件件装入或拆下；选中构件即可看到它的退出方向、所需退让距离，以及“现在为什么取不出来”。

不做刚体碰撞引擎——退让通道只用**轴对齐包围盒（AABB）扫掠区间**判断；几何遮挡、承重支撑、装配偏序是三类彼此独立的依赖，界面与引擎都分开呈现。

## 运行

需要 Node.js ≥ 18（仅用于启动静态服务器与跑测试；应用本身无第三方依赖）。

```bash
npm start            # 零依赖静态服务器，默认 http://127.0.0.1:8080
# 或：node tools/preview.mjs   （同一个服务器，默认 8080，PORT 可改）
```

浏览器打开 <http://127.0.0.1:8080> 即可。建议使用 Chrome / Edge / Safari 等支持 WebGL 的现代浏览器。

> 也可以用任意静态服务器（如 `python3 -m http.server 8080`）在仓库根目录启动。
> 直接双击 `index.html`（file://）时，浏览器会因 ES 模块/CORS 限制阻止 `src/app.js` 加载，请走 HTTP 服务。

## 测试

```bash
npm test             # node --test test/，29 个用例，全部通过
npm run check:materials   # 原有输入材料可读性检查
```

`test/engine.test.js` 直接对纯逻辑引擎断言，每个场景**同时检查装配状态（installed / tempSupports）与下一步可操作列表**（`removable / installable / operable`），覆盖：

- **退让不足**：华拱沿 +Z 需退让 2.8，交互斗在 0.4 处接触（缺口 2.4）；另有接触/贴面/截面错过/反向对称等 AABB 单元用例；
- **承重冲突**：栌斗通道畅通却是泥道拱的唯一支撑 → 判定码 `blocked-unsupported-gongX` 并禁止拆卸；加临时支撑后进入可操作列表；
- **临时支撑解除后的变化**：撤撑后栌斗重新被锁、列表回退；更深的“加撑→拆栌斗→撤撑”序列中泥道拱进入 `unsupported` 悬空诊断、装回栌斗成为可操作项；
- **公开样例约定**：`fixtures/sample.json` 的 `remove=left` 判定必须等于参考值 `blocked-unsupported-top`，并断言可操作列表为 `removable=['top'] / installable=['right']`；
- **撤销**：撤销拆卸同时恢复构件在位位置与临时支撑状态；被拒绝动作不入历史；
- **偏序环**：环样例 `requires` 环 `a→b→c→a` 成员精确识别，几何遮挡件 f 不在环内；主数据集 requires 为 DAG 且拓扑序满足前置在后；
- **播放干预**：两条交付脚本全程可执行；播放中用户提前拆掉后续步骤目标、或撤掉脚本依赖的临时支撑，播放器在首条失效步骤显式停下（`NOT_INSTALLED` / `blocked-unsupported-*`），且不继续应用后续动作；
- 超过十二件、坏数据等校验。

## 目录结构

```
index.html              页面骨架（顶栏 / 左构件列表 / 中 WebGL 舞台 / 右讲解面板 / 规则弹窗）
styles.css              全部样式（含响应式）
src/engine.js           纯领域引擎：归一化、AABB 通道、承重+临时支撑、偏序环、
                        动作校验、AssemblyStore 历史/撤销、可操作列表、脚本校验（Node 与浏览器共用）
src/webgl.js            原生 WebGL 渲染器：盒体/边线/网格/箭头/扫掠体/临时撑示意、
                        轨道相机、AABB 射线拾取、HTML 标签投影（无任何库）
src/app.js              控制器：数据载入、面板渲染、选择、动作、播放编排与手动干预停步
data/dougong.json       主数据集：10 件合成斗拱 + supports 承重图 + requires 偏序 DAG + 2 条脚本
data/cycle-demo.json    偏序含环教学样例：6 件（环内 a/b/c；e 被 f 几何遮挡但不在环内）
fixtures/sample.json    任务公开的最小输入与参考判定（引擎原生兼容其 supports 约定）
test/engine.test.js     测试套件
tools/serve-app.mjs     应用静态服务器（npm start）
tools/preview.mjs       仓库静态服务器（原输入材料预览命令，现已可同时托管应用）
tools/check-materials.mjs  原有材料检查（保持可用）
```

## 输入数据格式

数据集为 JSON（`data/*.json`），构件数 ≤ 12。核心字段：

```jsonc
{
  "id": "dougong-main",
  "title": "合成斗拱 · 十字层（10 件）",
  "parts": [
    {
      "id": "ludou",                 // 唯一 id
      "name": "栌斗",
      "kind": "大斗 · 中心承托",
      "fixed": false,                // true = 固定基座，不参与装入/拆下
      "color": [0.74, 0.53, 0.30],   // 可选，0..1 RGB
      "box": { "min": [-0.8, 1.2, -0.8], "max": [0.8, 2.1, 0.8] }, // 轴对齐长方体
      "exitDir": [1, 0, 0],          // 退出方向，限六个轴向单位向量
      "retreat": 2.4,                // 沿该方向需完成的退让距离
      "note": "讲解文案"
    }
  ],
  // 承重支撑，采用公开样例约定：键是“被支撑件”，值是“支撑它的构件 id 列表”
  "supports": { "gongX": ["ludou"], "ling": ["douW", "douE"] },
  // 装配偏序：键是构件，值是必须先装入的前置件（可有环，环会被检测并展示）
  "requires": { "gongX": ["ludou"] },
  "initialPresent": [],   // 可选；缺省全部在位
  "scripts": [
    {
      "id": "top-down", "title": "标准自上而下拆卸",
      "steps": [
        { "type": "remove", "id": "yanfang", "label": "拆下挑檐枋" },
        { "type": "addTemp", "target": "gongX", "label": "加临时支撑" },
        { "type": "removeTemp", "target": "gongX" }
      ]
    }
  ]
}
```

`fixtures/sample.json` 的极简形状（`supports: { top: [left, right] }` + `present` + `remove` + `expected`）无需改造即可被引擎归一化；应用内还会为它生成一套示意长方体以便 3D 展示。

## 判定语义（教学要点）

1. **几何通道**：对选中件，把其 AABB 沿 `exitDir` 平移 `[0, retreat]`。对每个在位障碍盒，先要求两个垂直轴投影都有正重叠（否则从旁边经过），再在运动轴上求重叠区间，得到首次接触距离 `contactT` 与缺口 `retreat - contactT`；行程内出现穿透即通道不足。贴面接触（深度为 0）不算穿透。
2. **能否卸掉（承重）**：拆卸 P 时，若 P 支撑着某个仍在位的 Q，而拆掉 P 后 Q 没有其他在位永久支撑、也没有指向 Q 的临时支撑，则阻止（码 `blocked-unsupported-<Q>`）。通道畅通也一样阻止——这就是“能退出 ≠ 允许卸掉”。
3. **临时支撑**：`tempSupports[targetId]` 只补偿承重（UI 中画为蓝色撑杆），不进入 AABB 通道；加撑解锁、撤撑立即恢复锁定；目标构件已拆后遗留的撑也可解除，撤销可还原该状态。
4. **装配偏序环**：Tarjan SCC / DFS 环检测只读取 `requires` 图；有环时列出环内成员并在 3D 紫色高亮。AABB 遮挡关系是运行时几何计算，不构成偏序边，不会被当成环。
5. **播放与干预**：播放按脚本逐步 `dispatch`；任何手动操作都会暂停自动播放并从当前进度重新 `evaluateScript`，第一条失效步骤以红色横幅 + 步骤标红显式停下并给出原因。

## 课堂操作建议（主数据集的三条线索）

- **退让不足**：默认选中「华拱」→ 红色箭头穿过「交互斗」方向，面板给出 0.4 接触 / 2.8 需求 / 2.4 缺口；点遮挡件可跳到「交互斗」，先拆它再拆华拱。
- **承重冲突 + 临时支撑**：选中「栌斗」→ 通道绿色畅通，但提示它是「泥道拱」的唯一支撑；点“为泥道拱加临时支撑”后栌斗进入可拆列表，可抽出栌斗；在「临时支撑」面板撤撑可看到判定恢复。
- **标准流程播放**：右栏选择“标准自上而下拆卸（9 步）”点播放；也可切换“加临时支撑后拆栌斗（11 步）”观察另一条合法路径。播放中手动抢拆某步构件，演示会在后续失效步停下。

输入材料（REQUEST.md、materials.json、fixtures/sample.json、tools/）为任务公开素材，许可 CC0-1.0；本应用新增代码同样可自由用于社团教学。
