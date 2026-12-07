# 运输箱二维铺装原型（有限候选 + 质心约束）

原创合成的虚构样例与原型实现，**不代表任何真实运输设备或行业标准**。仅使用 Node 内置模块、SVG 与浏览器原生能力，不引入求解器或第三方依赖。

## 运行

```sh
sh taskcheck.sh        # 运行 contract-consumer.mjs 与 test/task.test.mjs（Node 内置测试器）
node server.mjs        # 启动 Web 服务，默认 http://127.0.0.1:8787/
```

`server.mjs` 可用环境变量覆盖：`PACKING_PORT`（默认 8787）、`PACKING_HOST`（默认 127.0.0.1）、`PACKING_DATA`（状态 JSON 路径，默认 `data/state.json`；文件不存在时从 `fixtures/packing.json` 初始化）。

## 目录

- `src/core.mjs` — 纯函数求解器，导出 `planPacking(input)`、`candidateRect`、`buildReport`、`normalizeIncompatibleGroups`。
- `server.mjs` — 内置 `node:http` 服务 + JSON 文件持久化；导出 `createStore` / `createHandler` / `createServer` 供测试直接驱动。
- `public/index.html` — 单文件页面：SVG 箱内俯视图、重量/质心面板、候选切换、拖动吸附、固定/取消固定、无解原因与搜索汇总。
- `test/task.test.mjs` — 26 个测试，覆盖旋转尺寸、边界接触、gap、禁放区、质心反例与边界等号、固定冲突、字典序稳定选优、组配对、8×6 穷举性能与 HTTP 保存重载。
- `fixtures/packing.json` — 公开虚构输入（3 物件 / 2 箱）。
- `contract-consumer.mjs` / `fixture-check.mjs` / `taskcheck.sh` — 任务提供的见证与检查脚本（`taskcheck.sh` 仅把测试报告固定为 TAP 并把日志放到 `$TMPDIR`，检查项不变）。

## 输入契约（要点）

- `boxes[]`: `{id, width, height, maxWeight, balance:{x,y,width,height}, blocked:[{x,y,width,height}]}`；坐标与尺寸为整数。
- `items[]`: `{id, width, height, weight, gap?, group?, candidates:[{boxId,x,y,rotation}]}`；`rotation` 仅 `0/90`（90 交换宽高）；`candidateIndex` 是候选原数组从 0 开始的下标。
- `fixed`: `{itemId: candidateIndex}`，用户固定条件；`incompatibleGroups`: 组配对（支持 `[["dry","wet"]]`、`[{a,b}]`、`[{groups:[...]}]`、`{"dry":["wet"]}` 等写法）。
- 矩形与禁放区/物件占地均为**半开**矩形，仅边界接触不算重叠；`balance` 是**闭**矩形，质心在边界上允许。
- 同箱两物件：不得重叠，且沿 x 或 y 至少一个轴的净分离 `>= max(两物件 gap)`（取最大值，不相加，单轴满足即可）。
- 箱重为箱内物件 weight 之和（不含空箱重），不得超过 `maxWeight`；质心按旋转后矩形中心以重量加权，使用未舍入精确（整数交叉相乘）判定；空箱不检查质心。

## 求解与选优

在题设规模（≤8 物件、每物件 ≤6 候选、≤4 箱）内用确定性 DFS 穷举全部候选组合，增量剪枝（重量、两两碰撞/gap/组配对），每个完整布局再做精确质心判定。目标：

1. 非空箱数 `boxesUsed` 最少；
2. 箱数相同时，将放置三元组 `(boxId, itemId, candidateIndex)` 排序成序列，取字典序最小者（ID 按字符串字典序，下标按数值）。

`planPacking(input)` 返回 `{placements, boxesUsed, errors, search}`：成功时 `errors === []`，`placement` 含 `{itemId, boxId, candidateIndex}`（按输入物件顺序）；无解时 `placements === []`、`errors` 为带类别标签（`【边界】【禁放】【碰撞】【间距】【组配对】【重量】【质心】【固定】【搜索】`）的中文原因，并附 `search` 穷举统计（组合数、节点数、到达叶数、可行数、各类拒绝计数），同一输入重跑结果确定。

## HTTP API

| 方法与路径 | 作用 |
| --- | --- |
| `GET /api/state` | 返回 `{input, result, report}`（服务端保存的物件/候选/固定条件与最近求解结果） |
| `POST /api/input` | 保存一份完整输入（物件、候选、箱、fixed、组配对）并立即求解、落盘 |
| `POST /api/fix` |  body `{itemId, candidateIndex}`；`candidateIndex: null` 取消固定；保存后立即重排 |
| `POST /api/plan` | 按已保存的 `fixed` 重新求解全部物件 |
| `POST /api/reset` | 恢复 `fixtures/packing.json` 初始示例 |
| `GET /` | 托管 `public/index.html` |

页面上的拖动只把物件吸附到**该物件在当前箱内已列出的某个候选位姿**（松手提交候选下标），不产生任何新坐标；真正的校验与求解由 `src/core.mjs` 完成。
