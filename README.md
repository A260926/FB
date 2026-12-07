# 多尺码针织说明校对原型

给手工针织说明作者用的校对原型：左边编辑结构化的多尺码文字说明（JSON AST），
右边切换尺码，逐行 / 逐步查看活针、未织针、消耗与新产生的针；错误定位到具体操作的
源码路径。Node 服务保存说明版本与绑定的试算结果，并提供 HTTP 历史回看。

本项目只使用 **Node 内置模块** 和 **原生浏览器**（无框架、无依赖、无网络资源）。
`fixtures/knitting.json` 只定义一个自造的有限记号语言，不解释任何现实品牌缩写；
不做布料裁片、织机踏盘、环织、花样图识别或真实力学模拟。

## 运行

```sh
node server.mjs                 # 默认 http://127.0.0.1:8787
node server.mjs --port 3000     # 或 PORT=3000 node server.mjs
# 存储位置可用 KNITTING_STORE=/path/store.json 覆盖（默认 data/store.json）
```

打开浏览器访问 `http://127.0.0.1:8787`。

自检：

```sh
sh taskcheck.sh                 # 固定消费者 contract-consumer.mjs + 完整测试
node --test --test-reporter=tap test/task.test.mjs
node contract-consumer.mjs      # case_93ebf091_CONSUMER_OK
```

> `taskcheck.sh` 中测试命令固定使用 `--test-reporter=tap`：Node 26 的默认 reporter
> 在输出重定向时已是 spec，而脚本用 `# pass / # fail / # skipped` 的 TAP 汇总行做断言。

## 记号语言（`fixtures/knitting.json`）

```json
{
  "castOn": { "S": 4, "M": 6 },
  "rows": [
    { "id": "r1", "ops": [
      { "type": "size", "cases": {
          "S": [ { "type": "repeat", "count": 2, "ops": [ {"type":"k"}, {"type":"p"} ] } ],
          "M": [ { "type": "repeat", "count": 3, "ops": [ {"type":"k"}, {"type":"p"} ] } ]
      } }
    ] }
  ]
}
```

| 操作 | 消费 | 产出 | 身份规则 |
| --- | --- | --- | --- |
| `k` / `p` | 1 | 1 | 新身份，记录来源针 |
| `yo` | 0 | 1 | 新身份，无来源 |
| `dec2` | 2 | 1 | 新身份，记录两个来源 |
| `sl` | 1 | 1 | **同一身份原样移动** |
| `repeat` | — | — | `count` 必须是正整数，`ops` 为操作列表；展开实例带源码路径与迭代序号 |
| `size` | — | — | `cases[请求尺码]` 选择子列表；每次切尺码都从该尺码 castOn 全新解释 |
| `turn` | 0 | 0 | 只能是一行最外层 `ops` 的最后一条；结束行并反转方向 |

展开**不做字符串替换**：每个执行出现都带 `operationPath`（如
`rows[0].ops[0].cases.S[0].ops[1]`）、`path` 数组与 `iterations` 迭代链，
错误因此总能指回 JSON 里的具体节点；编辑器会按路径选中对应文本区间。

## 短行 / 回转模型（核心语义）

针床是一条有序线性针列。每个行边界保存 `{ direction, anchorIndex }`：

1. 行开始时冻结“从锚点沿当前方向走到物理边缘”的连续针身份序列 `frozen`；
   消费操作只能按顺序从冻结队列头部取针，本行新产出的针进入 `worked`，
   **同一行不可重复消费**。
2. 普通行必须耗尽 `frozen`，否则报 `UNDERCONSUMED`；`unworkedCount` 是
   “行开始时存在但本行未消费的整幅针数”（含另一侧暂不可达的保留区）。
3. `turn` 允许剩余：把边界移到本次遍历前端并反转方向。下一短行沿反向穿过
   刚形成的针段（冻结的是该段的反向身份序列），而不是把整幅重置成一个计数。
4. 连续短行回转后，后续完整行沿新方向走到边缘时会把先前保留区重新纳入
   （这些身份仍在针列中，被消费时带来源链），不会凭空新增针。
5. 错误行不提交状态；行内失败操作原子不生效，逐步轨迹保留上一成功步骤的针床快照，
   之后的行从最近一个完整成功行继续。

计数守恒：`outputCount = inputCount + yoCount - dec2Count`（k/p/sl 净值为 0）。

## 模块与 HTTP API

- `src/core.mjs`：`simulatePattern(pattern, size) -> { rows, errors, ... }`，
  另导出 `simulateAllSizes`、`formatPath`、`resolvePath`。
  - `row` 含 `id / rowIndex / direction(1|-1) / directionLabel / inputCount /
    outputCount / unworkedCount / frozen / reserved / operations / error /
    lineAfter / needleStart`；`operations` 每个步骤含 `type / operationPath / path /
    iterations / ok / consumes / produces / needle` 快照。
  - `error` 含 `code / message / rowId / rowIndex / operationPath / path / iterations`。
- `server.mjs`：零依赖 HTTP 服务；`createRequestHandler({ storeFile, publicDir })`
  导出处理器（测试可直接驱动，无需监听端口）。
  - `GET /api/health`
  - `GET /api/fixture`
  - `POST /api/simulate` `{ pattern, size }` → `{ result }`（无状态即时试算）
  - `POST /api/versions` `{ pattern, label?, note?, sizes? }` → 保存版本并固化
    所选（默认全部 castOn）尺码的试算结果，落盘 `data/store.json`
  - `GET /api/versions` → 版本摘要列表（含每尺码错误计数）
  - `GET /api/versions/:id` → 版本全文与绑定的 `simulations`
  - `POST /api/versions/:id/simulate` `{ size }` → 对该版本重算并写回
- `public/`：`index.html` + `styles.css` + `app.js`（原生 JS）。
  左侧 JSON 编辑器（路径定位、格式化、保存版本、历史列表），右侧尺码标签、
  行列表、错误定位、步骤条/步骤标签、针床 chips 对照与守恒统计。
- `test/task.test.mjs`：22 个测试，覆盖嵌套 repeat、多尺码隔离、yo/dec2 平衡、
  少/过消费、dec2 原子失败、连续短行回转（两种边界移动）、turn 规则、sl 身份、
  深层来源路径、固定消费者集成，以及经真实路由处理器的 HTTP 历史回看 /
  版本绑定 / 持久化 / 静态托管 / 路径穿越拦截。

## 版本绑定与“撤销编辑”

保存版本时，服务把**当时的 pattern 全文**与每个尺码的试算结果一起不可变地存入版本。
历史回看展示的错误路径永远来自该版本的文本；之后在编辑器里的修改只产生无状态
`/api/simulate` 结果（界面标记“即时试算 · 未保存版本”），不会改写旧版本，
因此撤销 / 修改编辑后不会拿旧错误位置去指新操作。
