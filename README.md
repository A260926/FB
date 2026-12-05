# 多路电源上电虚拟控制台（教学仿真）

面向嵌入式课程的纯合成电源上电顺序仿真：教师配置电源轨依赖、爬升时长、稳定观察窗与
失败动作，学生按启动后逐事件观察各路 **关闭 → 爬升 → 观察 → 就绪** 的完整过程。
所有电压都是合成数值，**不连接、不控制任何真实电源硬件**。

## 教学机制与需求对应

| 教学要求 | 实现方式 |
| --- | --- |
| 依赖要求持续稳定指定时长，单帧达标不算 | 每路记录连续合格段起点 `stableSince`，必须连续保持 `stableWindowMs`；定时到期与逐帧评估双保险 |
| 观察窗内短暂跌落重新计时 | 跌落即清零 `stableSince` 并取消待触发的稳定窗定时器，恢复后从 0 重新累计 |
| 上游失稳撤回下游就绪、按依赖逆序关闭 | 就绪轨跌回观察态，其全部下游按拓扑逆序（最末端先关）关断，恢复后自动按序重启 |
| 旧启动未结束时重试，旧定时事件不能误触发就绪 | 每轮启动代次号 +1；全部定时器取消 + 回调内代次校验双重隔离 |
| 依赖有环先给出具体环路 | DFS 染色还原完整环路（如 `A -> C -> B -> A`），环内及传递依赖者阻塞，环外独立电源照常运行 |
| 可推进时钟覆盖抖动/重试/逆序掉电 | 虚拟时钟（`internal/clock`）按虚拟时刻派发定时器，测试确定性推进，无真实时间依赖 |
| 页面逐事件解释原因 | 每个事件携带 `message`（发生了什么）与 `reason`（为什么），时间图标记悬停与事件流双重展示 |

## 目录结构

```
cmd/server/             net/http 入口（go:embed 打包前端）
internal/clock/         可手动推进的虚拟时钟与可取消定时器
internal/powerlab/      状态机、配置校验、环检测、内置示例（纯标准库）
  config.go             配置、校验、DFS 环检测、拓扑排序
  engine.go             上电/观察/就绪/故障/级联状态机与代次隔离
  scenario.go           三路级联+独立示例、依赖环示例、fixtures 适配器
internal/web/           HTTP 路由 + 静态资源
  static/               原生 JS Canvas 时间图与控制台页面（无第三方依赖）
fixtures/sample.json    公开参考输入（稳定窗 100ms，跌落后 190ms 就绪）
```

## 运行

```bash
go run ./cmd/server                      # 默认 127.0.0.1:8080，三路级联+独立示例
go run ./cmd/server -scenario cycle      # 依赖环示例
go run ./cmd/server -addr 127.0.0.1:9000
```

> 沙箱环境若禁止本地端口绑定，可用 `go test ./...` 验证全部行为；HTTP 层由
> `httptest` 记录仪测试，不依赖真实监听。

页面操作：启动/重新启动、按 10/50/100ms 或自定义步长推进时钟、自动推进、向任意电源轨
临时注入合成扰动、切换内置示例、直接编辑教师配置 JSON。

## HTTP API

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/state` | 当前快照（各路状态、电压、事件流、环报告） |
| GET | `/api/config` | 当前教师配置 |
| POST | `/api/config` | 替换配置并重建引擎（无效配置返回 400 与中文原因） |
| POST | `/api/start` | 开始新一轮（代次 +1，旧轮定时器全部作废） |
| POST | `/api/advance` | body `{"ms":50}`，推进虚拟时钟 |
| POST | `/api/glitch` | body `{"railId":"...","durationMs":30,"voltage":4.5}` 临时扰动 |
| GET | `/api/scenarios` | 内置 default / cycle 示例 |

## 状态与失败动作

- 状态：`off` 关闭、`ramping` 爬升中、`observing` 稳定观察中、`ready` 就绪、
  `failed` 失败、`blocked` 阻塞（环或上游永久关断）。
- `faultAction=retry`：跌破欠压门限后本路重新爬升；`shutdown`：关断保持并阻塞全部下游。
- 合格带内的短暂跌落（欠压门限之上）只重置稳定计时，不算故障。

## 测试

```bash
go test ./...            # 单元 + HTTP 测试
go test -race ./...      # 竞态检测
gofmt -l .               # 格式检查
node --check internal/web/static/app.js
node --check internal/web/static/chart.js
node tools/check-materials.mjs
```

覆盖要点：

- **参考值**：直接读取 `fixtures/sample.json`，验证跌落后恰在 **190ms** 就绪、
  t=100/180ms 不得提前就绪、清零事件落在 70ms。
- 三路级联依次上电的状态与就绪事件顺序、独立电源并行运行。
- 观察窗抖动重计时、就绪撤回、逆序掉电顺序（多级链路验证最下游先关）、自动恢复。
- 重试代次隔离（旧轮稳定窗/爬升定时器不得影响新轮）、级联关断取消下游待触发定时器。
- retry/shutdown 两种失败动作、依赖环具体环路与环外独立电源照常就绪。
- 大跳推进与 10ms 小步推进收敛到同一最终状态。

## 输入材料

`fixtures/sample.json`、`REQUEST.md` 为公开开发输入（CC0-1.0）；
`node tools/preview.mjs` 仍可预览原始材料，与本应用互不影响。
