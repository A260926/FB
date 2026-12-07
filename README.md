# 合成交通票价解释台

一个**虚构票制**的票价核对应用：帮助核对“这几次乘车为何这样计价”。
不接真实支付 / 售票 / 路线系统，不调用真实时区或外部票价服务；所有金额均为整数分。

## 运行

```sh
sh taskcheck.sh        # 结构检查 + contract-consumer + node:test 全套 HTTP 场景
node server.mjs        # 启动 HTTP 服务，默认 http://127.0.0.1:8787
# 可选：PORT=9000 HOST=127.0.0.1 FARE_STORE=/path/store.json node server.mjs
```

打开 `http://127.0.0.1:8787/` 即可使用页面。首次启动会在 `data/store.json` 写入两个内置合成记录
（`seed-fare-001` 对应 `fixtures/fare.json` 四次乘车；`seed-dayboundary-002` 是跨 04:00 服务日陷阱）。

依赖只有 Node 内置模块（Node ≥ 18，开发环境为 Node 26）与浏览器原生能力（fetch / 原生 DOM）。

## 目录

- `src/core.mjs` — 纯函数票价核心，导出 `priceDay(input)`、`evaluatePlan`、`findTrapPlans`、`diffVersions` 等。
- `server.mjs` — Node 内置 `http` 服务：静态页面 + JSON API + JSON 文件持久化（原记录 v1 与每个更正版本、每版解释）。
- `public/index.html` / `styles.css` / `app.js` — 原生前端：服务日时间轴、票覆盖与封顶归属、非法换乘显微镜、草稿试算、两版并排对比。
- `test/task.test.mjs` — `node:test` 端到端测试，经真实 HTTP（`listen(0)` + fetch）覆盖全部规定场景；
  若运行环境禁止本地 bind（EPERM），自动退化为驱动同一个 request listener 的进程内传输，路由与持久化逻辑完全一致。
- `fixtures/fare.json` — 虚构票制与样例乘次。

## 计价规则要点

- 服务日分界：`serviceDay = floor((minute - serviceDayStartMinute) / 1440)`；fixture 的 `serviceDayStartMinute=240` 即每天 04:00。
- 乘次按 `(minute, id)` 排序；每张票覆盖一段**连续、系统全匹配、不跨服务日**且未被其他票覆盖的乘次，不能跳过中间乘次。
- `windowMinutes=0` 的产品只能覆盖一乘次；多次票的后续乘次必须**严格早于** `firstMinute + windowMinutes`，恰在截止点不合法。
- `priceDay` 穷举覆盖全部乘次的合法票组合，按 `(最终总收费 ↑, 票数 ↓, productId 序列字典序, 稳定枚举顺序)` 选最优，
  不是逐乘次贪心。
- `dailyCap` 按服务日只累计 `capEligible` 票的实收；不合资格票原价实收且不占额度；
  按票覆盖首乘次顺序应用封顶，触发票只收剩余额度，`capApplied` 为原价总和与实收总和之差。
- 任何服务日不存在合法覆盖时返回 `total: null` 与非空 `errors`（如 `NO_LEGAL_COVER`），绝不返回漏掉乘次的成功总数。

## HTTP API 摘要

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/health` | 健康检查 |
| GET | `/api/fare` | 读取 `fixtures/fare.json` |
| GET | `/api/records` | 记录摘要列表 |
| POST | `/api/records` | 新建记录 `{title?, config?, rides?}`（缺省用 fixture） |
| GET | `/api/records/:id` | 完整记录（含全部版本与每版 analysis 解释） |
| POST | `/api/records/:id/correct` | 提交全量更正乘次 `{rides, note?}`，追加新版本并重算 |
| GET | `/api/records/:id/versions/:v` | 历史版本及其冻结解释 |
| GET | `/api/records/:id/compare?a=1&b=2` | 两版差异：乘次增删改 + 覆盖/封顶归属变化 |
| POST | `/api/price` | 单输入 `priceDay`（可含多服务日，按日分组分别封顶） |
| POST | `/api/preview` | 草稿试算 `{config?, rides}` |
| POST | `/api/evaluate` | 校验并计价指定方案 `{config, rides, plan, partial?}` |
