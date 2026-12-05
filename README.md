# 无人机课程 · 纯软件状态演练台

面向无人机课程课堂的**纯软件状态演练台**：教员设置起降点、虚拟围栏（含顶部高度）、
飞行高度与初始电量；学生在操纵页切换**手动 / 定高 / 返航**；二维 SVG 地图与高度尺
实时展示虚拟飞行；回放页逐帧重播并列出**每一次状态改变的原因**。

> 边界：本项目不连接任何真实飞控，不接入硬件，也不提供实飞参数。
> 所有速度、速率、坐标均为课堂虚拟教学刻度（单位标注为“虚拟米 / %/逻辑秒”）。

## 快速开始

需要 Go 1.27+（仅使用标准库，无第三方依赖）与 Node 18+（仅用于材料/前端检查脚本）。

```bash
go run .                 # 默认监听 127.0.0.1:8080
PORT=18080 go run .      # 自定义端口
```

打开：

| 页面 | 地址 | 用途 |
| --- | --- | --- |
| 门户 | http://127.0.0.1:8080/ | 两块控制页与回放入口 |
| 教员台 | http://127.0.0.1:8080/instructor.html | 参数设置、故障注入、暂停/继续、剧本装载、围栏等待处置、事件日志 |
| 学生操纵页 | http://127.0.0.1:8080/student.html | 手动/定高/返航切换、按住式方向与高度操纵（支持键盘）、明确接管 |
| 事件回放 | http://127.0.0.1:8080/replay.html | 时间轴逐帧回放地图+高度尺，事件时间线含完整原因，点击事件跳转 |

> 若在限制本地端口绑定的沙箱中启动出现 `bind: operation not permitted`，
> 请在沙箱外运行，或在沙箱设置中允许 `sandbox.network.allowLocalBinding`。
> 完整 HTTP 行为已由 `internal/server` 的 `httptest.ResponseRecorder` 测试覆盖，无需监听端口。

## 测试与检查

```bash
go test ./...                     # 状态机规则、剧本断言、HTTP API、embed 装配
bash tools/go-test.sh             # 一键：gofmt 检查 + vet + go test + 三个 Node 检查
                                  # （受限沙箱中默认 GOCACHE 不可用时自动回退到 $TMPDIR）
node tools/check-materials.mjs    # 原始输入材料可读性检查（任务脚手架自带）
node tools/frontend-smoke.mjs    # SVG 地图/高度尺渲染冒烟（DOM 桩）
node tools/page-smoke.mjs         # 三个页面脚本装配冒烟（DOM/BOM 桩）
```

Go 测试覆盖的课堂规则：

- `TestReturnLinkFenceScenario` / `scenarios_test.go`：主材料《回程中恢复链路与围栏冲突》
  完整执行——失联后爬升→回程→在围栏前进入 `wait-fence` 等待（停在边界外 1m，绝不进入
  围栏投影）；回程中链路恢复但模式仍为 `return-home`；学生 `takeover` 后才切手动。
- `TestFenceWaitCanBeResolvedByReplan`：等待状态可解释、可处置——新高度仍低于围栏顶时
  继续等待；提高到围栏顶以上后转爬升越障并返航着陆。
- `TestLowBatteryPriority`：电量降到阈值时 `low-descent` 覆盖 `return-home`，
  保持水平位置就地下降着陆，事件原因明确写明“优先于普通返航”。
- `TestPauseFreezeConsistency`（使用暂停剧本材料）：暂停后推进 20 秒逻辑步，
  逻辑时间/电量/位姿/模式阶段逐字段不变，暂停期学生指令被拒；恢复后时间、电量、运动
  从冻结点一致继续。
- `TestPublicFixtureSampleRule`：直接核对 `fixtures/sample.json` 的公开约定
  （`link=restored, takeover=false → expectedMode=return-home`）。
- `TestStudentModeGuards`、`TestGeometrySegmentRect`、`TestLoadScenariosFS`、
  `internal/server/server_test.go`、`main_test.go`：权限守卫、围栏几何、剧本 FS 加载、
  API 流程与内嵌资源装配。

## 课堂规则与状态模型

后端内核在 `internal/sim`，逻辑时间由 `Engine.Step(dt)` 确定性推进（测试直接调用），
服务器由标准库 `time.Ticker` 每 100ms 调用 `TickWall()`（推进 `0.1 × 时间倍率` 逻辑秒）。

```
顶层模式 Mode：manual（手动） │ alt-hold（定高） │ return-home（返航） │ low-descent（低电量强制下降）
返航阶段 Phase：climb（爬升） → return（回程） → descend（下降）；冲突时进入 wait-fence（等待）
链路 Link：ok / lost；运行状态 Status：ready / running / paused / landed
```

四条关键规则的实现位置：

1. **失联三阶段 + 围栏冲突等待**：`setLinkLocked(LinkLost)` → `enterReturnHomeLocked`
   置 `return-home/climb`；`updateReturnLocked` 依次推进；`returnCruiseLocked` 用
   Liang–Barsky 线段-矩形相交（`geometry.go`）裁决：当返航航线穿过围栏水平投影且
   `当前高度 < 围栏顶部` 时，移动到围栏前 `fenceClearance` 处并转入 `wait-fence`，
   事件携带 `WaitInfo`（返航高度、围栏顶、矩形、等待点、起降点）与中文原因；
   高度达到围栏顶以上才可通过。
2. **链路恢复不自动交权**：`setLinkLocked(LinkOK)` 只改 `Link` 并记录原因，
   模式/阶段/`takeover` 不变；只有学生显式 `set_mode(manual|alt-hold)` 或
   `takeover` 命令（且链路正常、未被低电量下降接管、未暂停/着陆）才退出返航，
   并产生“学生明确接管”事件。失联期间学生模式指令返回 409。
3. **低电量优先**：每个逻辑步先扣电量，再判定 `battery <= lowBattery`，
   若当前不是 `low-descent` 则 `enterLowDescentLocked` 立即接管；该模式在当前
   水平位置垂直下降着陆，学生切换模式被拒绝。
4. **暂停一致性**：`pauseLocked` 置 `StatusPaused`，`tickLocked` 在非 `running`
   时直接返回——不推进 `T`、不扣电量、不移动、不触发剧本；`resumeLocked` 后
   从同一逻辑时刻继续。暂停期间模式切换等指令被服务端拒绝。

每次状态改变（链路、模式、阶段、暂停、着陆、关键指令/剧本）都追加
`Event{Seq, T, Kind, Title, Reason, ModeFrom/To, PhaseFrom/To, LinkFrom/To, Wait}`，
`GET /api/replay` 返回全部事件与逐帧 `Frame`，回放页据此展示原因并重建态势。

## 课堂剧本材料（`scenarios/`，通过 `go:embed` 打包）

| 剧本 | 教学点 |
| --- | --- |
| `case_return_link_fence.json` | **主材料**：t=1s 失联→爬升；t=10s 回程中恢复链路（不接管）；t≈12s 返航高度 40m < 围栏顶 60m 且航线穿围栏→WAIT-FENCE（停在 x=-56，围栏边界 x=-55，停距 1m）；t=16s 学生明确接管 |
| `case_low_battery_priority.json` | 初始电量 30%、虚拟耗电 1%/s：t≈10s 电量到 20% 触发低电量强制下降，覆盖返航回程，原地着陆；t=12s 链路恢复不改变优先级 |
| `case_pause_consistency.json` | t=2s 失联爬升，t=5s 教员暂停（冻结点 alt≈19m、电量≈57.6%）；暂停后的恢复由教员/测试显式发出 |

剧本格式见 `internal/sim/scenario.go`：`config`（教员参数+可选起始位姿）、
`script[{at, cmd, ...}]`（定时指令，与 HTTP API 同一套命令）、`expect`（由
`internal/sim/scenarios_test.go` 通用断言执行：模式/阶段出现、标题与原因包含、
围栏不穿越、恢复未交权帧、暂停时刻等）。教员台“课堂剧本材料”卡片可一键载入运行。

## HTTP API（`internal/server`，JSON）

| 方法与路径 | 说明 |
| --- | --- |
| `GET /api/health` | 健康检查 |
| `GET /api/state` | 当前完整快照（模式/阶段/链路/暂停/电量/位姿/配置/事件） |
| `GET /api/events` | 全部状态改变事件（含原因） |
| `GET /api/replay` | `{config, events, frames}` 回放数据 |
| `GET /api/scenarios` | 内嵌剧本清单 |
| `POST /api/command` | 指令：`configure`、`start`、`pause`、`resume`、`reset`、`link_lost`、`link_restored`、`set_mode`、`takeover`、`manual_vector`、`set_speed`、`replan`、`load_scenario` |

指令被课堂规则拒绝时返回 HTTP 409 与 `{ok:false,error}`；JSON 请求体限制 1MiB。
前端每 ~180ms 轮询 `/api/state`，地图轨迹由客户端按逻辑时间增量累积。

## 目录结构

```
go.mod / main.go              # 模块与入口：embed web/ 与 scenarios/，Ticker 推进逻辑时间
internal/sim/                 # 领域内核（无任何外部依赖）
  types.go                    # 模式/阶段/链路/状态、Config/Event/Frame/State、默认参数与校验
  geometry.go                 # 线段-矩形围栏相交（Liang–Barsky）与运动逼近
  engine.go                   # 状态机、指令受理、步进管线、事件/帧记录、剧本触发
  scenario.go                 # 剧本与指令类型、JSON 解析、FS 加载
  *_test.go                   # 规则与材料测试
internal/server/              # net/http JSON API + 静态资源托管（含测试）
scenarios/*.json              # 三份课堂剧本材料与声明式断言
web/                          # 原生 JavaScript 两块控制页 + 回放页（无构建、无依赖）
  index.html                  # 门户
  instructor.html / student.html / replay.html
  assets/app.css common.js map.js instructor.js student.js replay.js
tools/                        # 材料检查、材料预览（脚手架）与前端冒烟脚本
fixtures/sample.json          # 公开最小输入与参考约定
```

## 原始输入材料

任务自带的公开输入材料保持不变：`materials.json` 指向 `fixtures/sample.json`，
`node tools/check-materials.mjs` 只校验材料可读性；`node tools/preview.mjs`
（默认 127.0.0.1:8080，可用 `PORT` 改端口）提供开发输入查阅页。
