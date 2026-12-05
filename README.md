# 舞台排练安全口令台（stagecue）

剧团排练中“有搭档接触的动作”的开始口令门控本地网页。记录**两名搭档、所需道具、场地安全区**；
两名搭档分别确认就绪、场务确认区域清空后，舞监才能发出开始口令。
任何人按停演都会立即锁住整段动作链；恢复后必须在**新一代确认轮**里重新取得三项确认，
旧轮次迟到的确认不能解锁。替换搭档会作废相关确认但不影响另一组已结束的动作；
同一道具被两组需要时明确显示占用冲突，并支持登记道具交接。

- 后端：**Go 标准库**（`net/http` / `encoding/json` / `embed` / `sync`），无任何第三方依赖
- 前端：**原生 HTML + CSS + JavaScript**，无框架、无构建步骤、无外部 CDN/字体
- 验证：`go test -race ./...` + 内置**可控消息回放**（CLI、Go 测试、网页回放面板三处共用同一状态机）
- 纯本地模拟，**不连接真实舞台设备**；状态只保存在 Go 进程内存中

## 快速开始

需要 Go 1.22 或更高版本（开发环境为 Go 1.27）。

```bash
go run ./cmd/server
# 看到日志后打开 http://127.0.0.1:8080
```

默认只监听 `127.0.0.1:8080`（与 `tools/preview.mjs` 的约定一致），可用环境变量覆盖：

```bash
PORT=18080 HOST=127.0.0.1 go run ./cmd/server
```

其他入口：

```bash
make run            # 启动服务
make test           # 全部 Go 测试
make race           # 竞态检测测试
make replay         # 运行三段可控消息回放（人类可读报告，失败退出码非 0）
make replay-json    # JSON 回放报告
bash scripts/verify.sh   # gofmt + vet + go test -race + 回放，一键验证
node tools/check-materials.mjs  # 任务附带输入材料的自检（与本应用实现无关）
```

> 若在受限沙箱中启动服务时报 `bind: operation not permitted`，是沙箱禁止监听本地端口所致；
> 在普通终端直接运行上述命令即可。HTTP 处理链路已由 `httptest`（不绑定端口）测试覆盖。

## 三段可操作的排练卡片

打开页面即载入三张卡片（也可点“重置为初始排练”恢复）：

| 卡片 | 动作链 | 搭档 A / B | 安全区 | 所需道具 |
| --- | --- | --- | --- | --- |
| 卡片一《托举·转身》 | 起势·握腕托举 → 落势·转身收剑 | 林岚 / 赵崎 | A区·舞台左前软垫区 | 青锋剑（训练钝剑） |
| 卡片二《扶持·行进》 | 并肩·扶持起步 → 三步·定点站稳 | 周禾 / 陈默 | B区·舞台中线防滑带 | 红木手杖 |
| 卡片三《披风·剑交接旋转》 | 披风交接·相拥旋转 → 接剑·收势入鞘 | 苏晚 / 韩冬 | C区·舞台右后圆弧区 | 青锋剑、星纹披风 |

卡片一与卡片三**共用青锋剑**，用于演示道具占用冲突与交接。

## 页面视图

顶部三个页签：

1. **🎛️ 舞监台**：三张卡片总览。每张卡片显示搭档（可内联替换）、安全区、道具、
   动作链进度、三个确认状态、**当前不能发口令的全部原因**、发口令/完成按钮；
   下方“道具占用板”显示每件道具的持有方与冲突，并可登记道具交接。
   三个确认胶囊也可在舞监台代录（演员本人在演员视图确认更符合分工）。
2. **🙋 演员大按钮**：先选择“我是 搭档A / 搭档B / 场务”，再选择卡片；
   页面给出一个超大确认按钮和当前三项确认状态。底部是任何人都可按的红色
   **停演大按钮**；停演后该视图显示锁定说明与“恢复排练”入口；口令发出后出现
   “开始！”横幅和“本动作完成”大按钮。可在两个浏览器标签分别扮演两名搭档。
3. **🧪 消息回放验证**：选择内置脚本，可“运行并验证断言”或“单步下一条”，
   逐条查看消息（含 `t` 逻辑时刻、`generation` 代次、同批次标记）、
   接受/拒绝结果与原因、断言明细；也可“运行全部验证”。

页面每秒轮询 `/api/state`，任一标签页的操作约 1 秒内同步到其他标签；
所有操作的响应也会立即刷新当前视图。

## 核心安全语义

- **门控顺序**：`停演锁定` → 卡片/轮次存在 → 代次匹配 → 搭档版本匹配 →
  A 确认 → B 确认 → 场务区域确认 → 道具无外部占用。`CueBlockers` 一次性返回
  全部阻塞原因，前端与回放断言共用这一份判定。
- **停演即锁整链**：`stop` 把全局 `Locked=true`、`LockEpoch+1`，并把每张在练卡片
  当前轮标记为 `stopped`（确认轮作废；已发口令的运行动作记为中断）。
  锁定期任何 `cue`/`confirm`/`complete`/`replace` 都被拒绝；排队动作（动作链中
  尚未成为当前动作的步骤）没有轮次、不可能被越过。
- **恢复=新一代轮次**：`resume` 解除锁定，并为每张在练卡片的当前动作开启
  `Generation+1` 的全新空确认轮。携带旧 `generation` 的迟到确认返回
  `stale_generation`，绝不可能解除锁定。这与 `fixtures/sample.json` 中
  `action.generation=2`、`lateReady.generation=1`、`expected="remain-blocked"`
  的公开约定一致（`internal/replay/replay_test.go` 直接读取该 fixture 验证）。
- **替换搭档**：`replace_partner` 只改目标卡片的姓名并递增 `PairVersion`，
  立即作废旧轮、开启新一代；其他卡片（含已 `finished` 的组）的状态和
  `Done` 历史中的搭档姓名快照不受影响。
- **道具占用**：口令通过时为卡片所需道具建立占用（`active`）；动作完成后道具转为
  `held`（仍归该组，不会自动漂给他人）；`prop_handoff` 显式转移占用权，
  且校验道具存在、交出方确为当前持有方、双方不同卡片；空闲道具的交接与
  错误交出方的交接都会被拒绝并说明原因。

## 可控消息回放

回放脚本与线上服务调用同一个纯函数 `core.Reduce(state, msg)`；`Engine` 只是
加锁串行化的包装。脚本用 `at` 表示逻辑到达时刻，相同 `at` + 相同 `batch`
表示“同时到达”的批次，批次内按脚本顺序线性化。

| 脚本 ID | 验证内容 | 关键断言 |
| --- | --- | --- |
| `race-stop-first` | 停演与开始同批到达，顺序 A：`[stop, cue]` | 停演立即上锁；同批 cue 得 `locked`；锁后重复 cue 被拒；恢复后第 1 代迟到确认得 `stale_generation`；第 2 代三项确认后 cue 成功；排队动作未被越过 |
| `race-start-first` | 同批顺序 B：`[cue, stop]` | cue 先被线性化接受，stop 紧随中断运行轮并上锁；之后 cue 被拒；恢复重确认流程同样收敛到安全状态 |
| `replace-c1-after-c2-finished` | 卡片二整链结束后替换卡片一搭档 B | c2 保持 `finished`、两条 Done 与姓名快照不变；c1 换代为 gen2 且新轮确认全空；两条旧代迟到确认被拒；新搭档高翔重新确认后 cue 成功；替换后消息全部只作用于 c1 |
| `handoff-sword-c1-to-c3` | 青锋剑冲突与交接 | c1 发令占用（active）→ 整链结束持有（held）；c3 三次确认后 cue 得 `prop_conflict` 且冲突指向 c1；错误交接（c2→c3）得 `handoff_holder_mismatch`；空闲手杖交接得 `handoff_no_occupancy`；正式 c1→c3 交接后 c3 cue 成功 |

运行：

```bash
go run ./cmd/replay          # 完整中文轨迹 + 每条断言 ✓/✗，全过输出 ALL_REPLAY_CHECKS_PASS
go run ./cmd/replay --json   # 机器可读报告
go run ./cmd/replay race     # 只跑 ID/标题含 race 的主题
go test ./internal/replay -v # 测试方式运行（含 fixture 约定测试）
```

网页“消息回放验证”页签调用 `/api/scenarios` 取得脚本与消息，
`/api/replay/prefix` 支持单步，`/api/replay/run` 与 `/api/replay/run-all`
执行断言。

## HTTP API（仅本地）

| 方法与路径 | 说明 |
| --- | --- |
| `GET /api/health` | 健康检查 |
| `GET /api/state` | 完整状态（卡片含派生 `canCue`/`blockers`、道具占用、锁定信息、审计日志） |
| `POST /api/events` | 提交一条消息；请求体即 `core.Msg`，返回 `{outcome, state}` |
| `POST /api/reset` | 重置为初始三张卡片 |
| `GET /api/scenarios` | 回放脚本 DTO（消息 + 断言元数据） |
| `POST /api/replay/run` | `{scriptId}` → 单个脚本报告（步骤轨迹 + 断言结果 + 最终状态） |
| `POST /api/replay/run-all` | 全部主题报告 |
| `POST /api/replay/prefix` | `{scriptId, upTo}` → 前 N 条消息的回放步骤与状态（单步） |
| `GET /`、`/app.js`、`/styles.css` | 内嵌前端静态资源 |

消息类型：`confirm`（`role:"a"|"b"|"zone"`）、`confirm_zone`、`cue`、
`complete`、`stop`、`resume`、`replace_partner`（`slot:"a"|"b"` + `name`）、
`prop_handoff`（`prop` + `from` + `to`）、`reset`。可选字段：
`at`（逻辑时刻）、`batch`（同批标记）、`generation`（指定确认轮代次，0=当前轮）、
`by`、`note`、`time`。

示例：

```bash
curl -s http://127.0.0.1:8080/api/state | head
curl -s -X POST http://127.0.0.1:8080/api/events \
  -H 'Content-Type: application/json' \
  -d '{"type":"confirm","card":"c1","role":"a","by":"林岚"}'
curl -s -X POST http://127.0.0.1:8080/api/replay/run \
  -H 'Content-Type: application/json' -d '{"scriptId":"race-stop-first"}'
```

## 目录结构

```
cmd/server/main.go          HTTP 服务入口（HOST/PORT，默认 127.0.0.1:8080）
cmd/replay/main.go          可控消息回放 CLI（人类报告 / --json / 主题过滤）
internal/core/
  model.go                  领域类型、消息、事件、结果、拒绝码
  seed.go                   三段卡片/安全区/道具种子 + NewState 构造器
  view.go                   CueBlockers 门控判定、RefreshViews、状态深拷贝
  reduce.go                 Reduce：全部消息的状态转移与安全规则（纯函数）
  engine.go                 互斥串行化的并发安全 Engine
  core_test.go              门控/停演/换代/替换/冲突交接/并发竞争/重置测试
internal/replay/
  runner.go                 脚本运行器、断言、Prefix、DTO
  scenarios.go              三个主题、四个可控脚本与断言
  replay_test.go            全部脚本通过 + fixtures/sample.json 公开约定测试
internal/httpserver/
  server.go                 路由与 JSON 处理（标准库 ServeMux 方法模式）
  server_test.go            handler/API/内嵌资源测试（httptest 不绑定端口）
internal/assets/
  assets.go                 //go:embed static
  static/index.html         页面骨架（舞监台 / 演员大按钮 / 回放三页签）
  static/styles.css         剧场后台深色主题、大按钮、响应式与动效
  static/app.js             状态轮询、渲染、事件委托、回放单步/断言面板
scripts/verify.sh           一键验证
Makefile                    常用命令
fixtures/sample.json        任务提供的合成输入与公开参考值（未修改）
REQUEST.md / materials.json / tools/  任务输入材料与材料自检/预览工具（原样保留）
```

## 设计说明

- **确定性优先**：领域规则全部在纯 reducer 中，时间戳/姓名等只作为消息字段进入；
  回放脚本用逻辑 `at` 与批次表达“同时到达”，因此“停演与开始同时到达”可以被
  精确、可重复地验证，而不依赖真实调度时序。`Engine` 的互斥锁保证真实 HTTP
  并发请求同样被线性化；`TestEngineSerializesConcurrentStopAndCue` 以 30 轮
  并发 stop/cue 验证两种线性化结局都满足安全不变量。
- **失败可见**：所有被拒消息都返回稳定的机器可读 `code` 与中文 `reason`，
  并写入审计 `Log`；卡片的 `blockers` 由后端统一计算，页面直接渲染，
  避免前后端各写一套门控规则。
- **本地与离线**：前端资源通过 `go:embed` 打进二进制，无任何外部网络依赖；
  不访问真实舞台设备或任何远程服务。
