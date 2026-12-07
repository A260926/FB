# 电测夹具针路规划（软件规划演示）

本目录是从零开发的公开输入与只读起点。应用只做软件规划与演示，**不发送任何硬件控制命令**；
节点、有向边、闭电压区间与继电器互斥组全部由输入 fixture 给定，不额外推断行业电气规则。
公开样例 `data/scenario.json` 与 3.3V 数值是人工构造的合成输入
（`provenance: 人工构造的公开合成输入`），不声称来自行业标准。

## 运行

```bash
# 本地 Web 服务（默认 127.0.0.1:8080，可用 -addr 指定监听地址）
go run ./cmd/app -addr 127.0.0.1:8080
# 打开 http://127.0.0.1:8080/ 查看交互式原生 JS 页面（SVG 接线图、相位选择、
# 双针路高亮、相邻相位闭合/断开开关、边编辑后整段重算、无解见证展示）
```

回归入口（三组 taskcheck 回归 + 公开 HTTP 消费者 + 构建）：

```bash
bash task_support/run.sh
```

它依次运行 `app/task_cases_test.go` 中的 `TestTaskNormal`、`TestTaskInteraction`、
`TestTaskFailure`（使用 `task_support/taskcheck.Run` 与 `c.Check`），再运行
不可由自写测试替代的公开消费者 `task_support/contract`，最后 `go build -o .task-build-app ./cmd/app`。

只读原材料入口保持不变：`GET /input` 返回 `NewHandler` 初始化时的原始 JSON
（由 `starter.NewReader` 提供）。

## HTTP 接口

- `POST /api/plan`，请求体 `{}`：对当前图联合规划完整相位序列。
  成功返回
  ```json
  {"totalSwitchToggles": 8,
   "phases":[{"id":"p1","drive":["r1","r2"],"sense":["r3","r4"],
              "open":[],"close":["r1","r2","r3","r4"]}, ...]}
  ```
  其中 `open/close` 是相对上一相位闭合集（p1 的前集为空，即全部开关初始断开）
  的对称差，按边 ID 排序；`totalSwitchToggles` 为各相邻闭合集对称差之和
  （不计结束后的全断开）。同优方案按相位顺序、每相位 drive 然后 sense 的
  边 ID 序列字典序唯一确定。
- 无解时 HTTP 仍为 200，返回
  ```json
  {"unsatisfiable":true,"phase":"最早无可延展前缀的相位ID",
   "witness":{"constraint":"方向|电压|互斥|双路分离","nodes":[...],"edges":[...]}}
  ```
  且不返回任何 `phases`（不保留半段结果）。
- `GET /api/graph`：读取当前图（最近一次合法 PUT 或初始化 fixture）。
- `PUT /api/graph`：请求体为完整新 fixture；合法则整体替换并返回新图，
  非法则 HTTP 400 与 `{"error":...}` 且当前图保持不变。
- `GET /`、`GET /index.html`：内嵌的原生 JS 交互页面（无外部依赖）。

`app.NewHandler(input []byte) http.Handler` 接收初始化 JSON；初始 JSON 语法或
语义非法时不 panic，API 请求显式返回 HTTP 400 JSON。

## 规划规则与规模上限

- 每个相位同时求两条**有向简单路径**：drive 通道 → 目标 terminal、
  sense 通道 → 同一 terminal；两条路径只允许在终点相交，不共用中间节点或边。
- 路径不得穿过其他通道（kind 为 drive/sense 或被任意相位引用为 drive/sense 的节点）
  或其他 terminal。
- 每条所用边的闭区间 `[minV,maxV]` 必须包含该相位有效电压
  （相位 `voltage` 覆盖根 `voltage`）。
- 每个 `exclusiveGroups` 组内的边在同一相位最多闭合一条；边 ID 即独立开关。
- 上限：12 节点、20 边、6 相位。求解器对每相位枚举全部合法双路配置，
  再用按“当前闭合边集合掩码”的动态规划联合最小化翻转总数并做字典序平局裁决；
  局部最短路不保证总体翻转最优（`TestTaskNormal` 内含必须放弃 p1 局部最短路
  以减少后续翻转的用例）。

## 目录

- `app/`：模型与校验（`model.go`）、求解器与见证诊断（`solver.go`）、
  HTTP Handler 与内嵌页面（`handler.go`、`index.html`）、任务回归（`task_cases_test.go`）。
- `cmd/app/`：本地 Web 服务入口（`-addr`、`-input`）。
- `starter/`：只读 `/input` 起点 Handler（保留）。
- `task_support/`：`run.sh`、`taskcheck`、公开 HTTP 消费者 `contract`、基线 `baseline`。
- `data/scenario.json`：公开样例 fixture。
