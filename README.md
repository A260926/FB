# 合成轮作工作台

用于讲解**多季规划**的小型轮作工作台。所有数字都来自 [`fixtures/rotation.json`](fixtures/rotation.json) 的合成状态转移表，仅供模型讲解：**不给现实种植建议，也不接天气、传感器或农资/库存系统。**

## 模型（公开范围）

- 最多 2 块地、3 季、4 种作物（可含一个 `family: null` 的休耕项）。
- 所有资源与产出都是**非负整数**；`nitrogenDelta` 可为负。
- 某地块本季 **开始氮** 必须 ≥ 作物 `minNitrogen`；结束状态为 `min(nitrogenCap, 开始 + nitrogenDelta)`；若结束值 < 0 则该选择不合法。
- 产出、用水**直接**取作物表的 `yield`、`water`，不叠加气候/农学系数。
- `familyRest[f] = r`：本季前 `r` 季内出现过家族 `f` 就不能再种 `f`；`family=null` 不受休作限制，但仍占一季。`previousFamilies` 是从早到晚的计划前历史，规划不会把它清零。
- 每地块每季**恰好选一个作物**；所有地块同一季的 `water` 之和 ≤ 该季 `waterBudget`。
- 用户 `fixed`（`plotId` + 从 0 开始的 `season` + `cropId`）是硬约束，求解器不会为可行性偷偷改动它。

### 目标与平局

1. 三季 **总 yield 最大**；
2. 同产出时 **总 water 最小**；
3. 再按 `(season, plotId)` 排序的 `cropId` 序列，按 **Unicode 码点** 字典序取最小。

求解是整体搜索（≤ 2×3×4 的完整候选空间），不会逐地块/逐季贪心拼接。

### 结果状态

- `status: "ok"`：`plan` 按 season、plotId 排序，每项含 `plotId`、`season`、`cropId`、`nitrogenBefore`、`nitrogenAfter`。
- `status: "infeasible"`：范围内无合法计划，`plan = null`，`errors` 给出真实拒绝原因与受影响季（不是数学最小冲突核，也不会拿局部计划冒充成功）。
- `status: "invalid"`：输入本身非法，`plan = null`。

## 接口

`src/core.mjs` 导出：

```js
planRotation(input) // -> { status, plan, totalYield, totalWater, errors }
```

`server.mjs` 导出 `createApp()`（返回 `{ handle, state }`）与 `startServer()`。HTTP 端点：

| 方法 | 路径 | 作用 |
| --- | --- | --- |
| `GET` | `/api/health` | 健康检查 |
| `GET` | `/api/fixture` | 读取合成表 |
| `POST` | `/api/plan` | 对任意输入直接求一次 `planRotation` |
| `GET` | `/api/plans`、`/api/plans/current` | 读取已保存/已应用方案与历史 |
| `POST` | `/api/plans` | 保存方案（非法/不可行时返回 422，不存储） |
| `POST` | `/api/plans/preview` | **只预览候选**，不改变已应用方案，并返回与已应用方案的 diff |
| `POST` | `/api/plans/apply` | 把当前选择固化为新的不可变版本 |
| `POST` | `/api/plans/undo` | 撤销最近一次已应用更改 |
| `GET` | `/api/plans/versions/:n` | 回看旧版本；用它**当时的作物表**重算 |

## 界面

`public/index.html` + `public/app.js` + `public/style.css`，原生浏览器模块，无构建步骤、无第三方依赖：

- 按地块 × 季节编辑作物选择，可固定/解除某一季；
- 显示每季开始/结束养分、用水、产出，以及下一季受什么限制；
- 仅预览候选、比较已应用与候选、应用、撤销、回看旧版本。

## 运行

```sh
node server.mjs          # 默认 http://127.0.0.1:8080
```

> 注意：本环境禁止本地端口监听（`listen EPERM`）。要在此环境验证服务，请使用测试里的内存 HTTP 传输（`test/in-memory-http.mjs`），它仍在真实 Node HTTP 栈上收发字节。

## 测试

```sh
node --test test/task.test.mjs
# 或（tap 报告器）
npm test
```

`sh taskcheck.sh` 会运行固定消费者 `contract-consumer.mjs` 和 `test/task.test.mjs`，并校验 `# pass` / `# fail 0` / `# skipped 0`。

公开见证：A/B 起始氮均为 2、每季水上限 2 时，可依次得到
`[A cereal / B fallow]`、`[A fallow / B cereal]`、`[A legume / B legume]`，
**总产出 14、总用水 6**。该结果来自公开合成表，不代表现实作物数据。
