# 样品标签打印工作台（本地）

面向小批量样品标签的本地打印工作台：使用 `fixtures/labels.json` 中的原创样品文本与毫米纸张模板，
不连接库存系统、不扫码入库、不依赖任何第三方包（仅 Node 内置模块 + SVG + 原生浏览器打印）。

## 运行

```sh
node server.mjs            # 默认 http://127.0.0.1:8787
PORT=8787 node server.mjs  # 自定义端口
```

浏览器打开 `http://127.0.0.1:8787/`。首次启动会从 `fixtures/labels.json` 播种：
纸张实例 `sheet-a`（`usedSlots: [0,3]`）、两个稳定 labelId（`sample-a/sample-b`）、
一份恒等校准作为“上次有效配置”。所有状态保存在 `data/workbench.json`（可用
`WORKBENCH_DATA=/path/store.json` 或 `--data-file=` 覆盖）。

校验：

```sh
sh taskcheck.sh            # 固定消费者 contract-consumer.mjs + test/task.test.mjs（TAP 门禁）
node fixture-check.mjs     # 仅样例结构检查
```

> 说明：`taskcheck.sh` 显式使用 `--test-reporter=tap`，因为 Node 26 对非 TTY 默认输出 spec
> 报告器，而脚本的三道门禁按 TAP 汇总行（`# pass / # fail / # skipped`）断言。

## 工作流与关键不变量

1. **整张纸槽位**：SVG 按毫米绘制 `rows×cols` 个槽，slotIndex 行优先从 0 编号；
   模板给出纸张尺寸、起点 `originX/Y`、格宽格高 `slotWidth/Height`、间距 `gapX/Y`。
2. **撕格掩码**：“标记已撕掉”模式点击槽位即切换该纸张实例的 `usedSlots`；排版与
   `layoutLabels` 自动跳过掩码槽。每张纸（同一模板可新建多张）拥有**独立** `usedSlots`。
3. **拖选排版**：标签卡片可拖到槽位，也可点选后点槽位，或勾选后“放入最小空槽”；
   已放入的标签可拖到别的槽、点“移空槽”或移出。保存排版即产生/更新 `printInstanceId`。
4. **三点校准**：打印三个校准十字（`/calibration-print`），量出实际毫米坐标填入。
   `src/core.mjs` 的 `solveAffine` 由三对不共线点求 SVG 约定矩阵 `[a,b,c,d,e,f]`
   （`x'=a·x+c·y+e`，`y'=b·x+d·y+f`），包含平移/缩放/旋转/错切，**不是整体加偏移**。
   - 逻辑点或实测点共线/重合 → 拒绝；线性部分行列式为负（反射/镜像）→ 拒绝；
     变换后任一槽位框四角超出 `printable` → 拒绝并返回 `exceededSlots`。
   - 校准失败时服务端**保留上次有效矩阵**，界面错误面板列出原因与超出槽位。
   - 屏幕打印预览、`/print/:batchId` 打印页、`#print-root` 与浏览器打印全部使用同一矩阵、
     同一份 `buildPrintSvg`（浏览器通过 `/core.mjs` 复用服务端同款代码），每个标签组只应用一次变换。
5. **完成确认与取消语义**：`window.print()` 后浏览器可能取消也可能打印，`afterprint`
   不写任何状态；只有用户显式点击“✅ 已经印到这张纸”才调用 confirm：写打印记录、
   实例置 `printed`、把本次槽位加入该纸 `usedSlots`。确认按批次（及可选 `clientConfirmId`）
   幂等：重发/并发重试不重复消耗槽位、不重复写记录。刷新后未确认草稿仍在服务端，可继续排版。
6. **重印谱系**：仅 `printed` 实例可重印。`POST /api/reprints` 关联原 `labelId` 与原
   `printInstanceId`（`lineage.reprintOf / generation`），新建批次与新打印实例并分配新空槽；
   重印不新增样品标签、不改原实例、不清原纸 `usedSlots`；新槽在重印批次被确认时才消耗。
7. **已完成实例不可原地改**：已确认批次的 `PUT /api/batches/:id/layout` 返回 409
   `BATCH_CONFIRMED_LOCKED`；未确认实例换槽位时 `printInstanceId` 保持稳定。

## 代码结构

- `src/core.mjs` — 纯逻辑（无 Node/DOM 依赖，浏览器与服务端共用）：槽位几何、
  仿射求解与校验、`layoutLabels(input) -> { placements, errors }`（placement 含
  `labelId, slotIndex, x, y, width, height, transform`）、打印 SVG/HTML 与校准十字页构建。
- `src/store.mjs` — JSON 持久化与领域操作：模板、纸张实例、标签、校准配置、批次、
  打印实例谱系、打印记录、幂等确认令牌。
- `server.mjs` — 仅用 `node:http` 等内置模块的 API + 静态服务 + 毫米打印/校准页；
  导出 `createServer({dataFile})` 与 `createRequestHandler(store)`（测试以内存 req/res 驱动）。
- `public/index.html` / `styles.css` / `app.js` — 工作台界面与交互。
- `test/task.test.mjs` — 24 个测试，真实覆盖：固定消费者契约、仿射数学（往返/反射/共线/越界）、
  校准失败保留旧配置、打印 CSS 毫米尺寸与矩阵、掩码与重复/越界、纸张隔离、
  换槽实例稳定、确认幂等与并发、重印谱系与跨纸隔离、取消不产生记录、落盘重启恢复、依赖边界。

## HTTP API 摘要

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/state` | 全部持久化状态 |
| POST | `/api/sheets` | 同模板新建纸张实例（`{templateId?}`） |
| POST | `/api/sheets/:id/slots/:i/mark` | 标记/取消槽位 `{used}` |
| POST | `/api/sheets/:id/calibration` | 提交三点校准 `{logical, measured}`（失败 422 + `exceededSlots`） |
| POST | `/api/batches` | 创建/复用当前纸的普通草稿 `{sheetId}` |
| PUT | `/api/batches/:id/layout` | 保存排版 `{assignments:[{labelId,slotIndex}]}` |
| POST | `/api/batches/:id/confirm` | 显式确认完成（幂等，可选 `{clientConfirmId}`） |
| POST | `/api/reprints` | 重印 `{originPrintInstanceId, sheetId?, slotIndex?}` |
| GET | `/api/labels/:id/history` | 按稳定 labelId 聚合实例谱系 |
| GET | `/print/:batchId` | 服务端渲染的毫米尺寸打印页（含校准矩阵） |
| GET | `/calibration-print?sheetId=` | 三个校准十字打印页 |
| GET | `/core.mjs` | 浏览器复用的核心逻辑模块 |
