# LDPC 软判决教学工作台

一个自包含、纯 Node 内置模块 + 原生浏览器/SVG 的 LDPC 软判决演示工作台。
它用**自定义的合成数值策略**讲解 flooding / layered 两种调度、消息方向、
排除本边、校验综合征和停止原因，不宣称符合任何通信标准。

## 运行

```sh
node server.mjs          # http://127.0.0.1:3000
# 或指定端口/数据目录
PORT=8080 LDPC_DATA_DIR=./data node server.mjs
```

浏览器打开后即可编辑矩阵、LLR、固定比特和归一化系数，切换调度，
运行 / 单步 / 复位，点击 Tanner 图上的边查看该边本轮使用的旧/新消息。
保存的实验版本通过本服务的 `/api/versions` 接口落盘到 `data/`。

## 数值策略（自定义，公开）

- `H` 最多 8 行 12 列，元素只允许 0/1；`llr` 长度等于列数，均为有限数；
  正 LLR 偏向 0，负 LLR 偏向 1，恰好 0 硬判 0。
- `alpha ∈ (0,1]`，`clip > 0` 有限，`maxIterations ∈ 1..50`，
  `schedule ∈ {flooding, layered}`。
- `fixedBits` 以十进制列号为键。固定 1 使该行右端奇偶 `b` 翻转；先对各行
  消元后做 GF(2) 一致性判断，矛盾直接返回 `inconsistent`。固定比特输出原值，
  其 `posterior` 为 `null`，从不把固定位近似成无穷 LLR。
- 自由变量基础 `L = clip(llr, [-clip, clip])`；所有消息也裁剪到此范围。
- 校验边 `j→i` 的新值 = `(-1)^b × alpha × (其他边 q 符号之积) × (其他边 |q| 最小值)`；
  必须排除本边。`sign(0)=+1`，但任何零幅度使结果幅度为 0。
- 度 1 行直接发 `(-1)^b × clip`（不乘 alpha）；消元后度 0 且 `b=0` 的行忽略。
- **flooding**：初始化 `q=L, r=0`；每轮所有新 `r` 只读上一轮 `q`；再对每个自由变量
  计算未裁剪的 `S = L + Σ new r`，显示 `posterior = clip(S)`；下一轮
  `q(i→j) = clip(S - r(j→i))`（不是先裁剪 `S` 再减本边）。
- **layered**：初始化未裁剪 `B = L, r = 0`；每轮按行号递增，该行
  `q = clip(B - old r)`，整行新 `r` 由同一批 `q` 同时算出，然后
  `B += new r - old r`；后续行立即看到更新后的 `B`，显示时才裁剪。
- 初始硬判已合法则 0 轮停止；否则只在完整一轮后回填固定比特并检查原始 `H`
  综合征：合法为 `converged`，到达轮数仍不合法为 `limit`。
  `converged` 只表示找到合法码字，不保证最大似然或发送原字；
  `limit` 也不证明方程无解。

## 输出 `decodeLDPC(input)`

`{status, bits, syndrome, posterior, iterations, trace, errors}`

- `trace` 从第一完整轮起（不存第 0 轮）。每轮含 `checkMessages`、
  `variableMessages`（均为 `{row, column, value}`，按 row 后 column 排序）、
  本轮结束 `posterior` 与 `bits`/`syndrome`。
- layered 额外含 `rows: [{row, before, after}]`，为该行更新前后全部自由变量的
  未裁剪 `B`；`variableMessages` 是该行更新前使用的 `q`。
- flooding 的 `variableMessages` 是本轮更新 `r` 后算出的下一轮 `q`；
  另有 `checkInputs` 记录校验节点本轮消费的 `q`。即使本轮刚收敛也必须记录。
- `invalid` / `inconsistent` 的 `bits`/`syndrome`/`posterior` 为 `null`，
  `iterations` 为 0，`trace` 为空；`limit` 保留最后候选与全部轨迹。

## 测试

```sh
sh taskcheck.sh
```

`test/task.test.mjs` 使用 Node 内置 `node:test`，覆盖排除本边、裁剪顺序、
跨轮消息保留、度 1、零 LLR、固定比特导致多行联立矛盾、两种调度差异、
0 轮收敛、limit，以及 HTTP 版本的保存/读取/删除与“编辑输入后旧运行失效”。
