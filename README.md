# 消防社团 · 教室搜索演练台

把纸面教室平面图上的搜索演练搬成本地网页：教员划分房间、门和出口，学生控制虚拟小队逐区进入、
标记搜索完成并沿移动路线放置安全绳。后端只用 **Go 标准库**，前端是原生 **JavaScript + SVG**，
无任何第三方依赖、不联网、不连接传感器。

> ⚠️ 本项目仅用于规则明确的课堂桌面训练，不连接传感器、不采集现场数据，**不作为任何真实救援指导**。

输入材料（`REQUEST.md`、`materials.json`、`fixtures/sample.json`、`tools/`）保持原样，
材料检查仍可运行：`node tools/check-materials.mjs`。

## 运行

需要 Go 1.22+（开发环境为 Go 1.27）。

```bash
go run ./cmd/drill-server
# 然后浏览器打开 http://127.0.0.1:8090
```

默认监听 `127.0.0.1:8090`；可用 `PORT=8080` 或 `ADDR=127.0.0.1:9000` 覆盖。
前端三件套通过 `//go:embed` 编进二进制，也可以 `go build -o drill-server ./cmd/drill-server` 后直接运行。

页面右上角“▶ 播放交叉演练脚本”会自动上演与 Go 测试同一剧本：
红队走南廊西段进教室4、蓝队走东段进会议室，两队在回路南廊同段相向交叉并互换房间、
各自留下搜索来源，随后教员关闭出口门 A/B，右侧逐队给出绳链中断原因与退回节点；
“↺ 重置轮次”可清空重来。

## 地图材料

默认场景 `internal/drill/scenario_default.go`（坐标即 SVG viewBox `0 0 1060 700`）：

- **双出口**：`EX_A`（西，出口门 DA）、`EX_B`（东，出口门 DB）；
- **回路走廊**：`C_NW→C_T1→C_T2→C_NE→C_R3→C_E→C_SE→C_B2→C_B1→C_SW→C_L6→C_W→C_NW` 闭合环；
- **6 个房间**：教室1/2/3/4、会议室、器材室，各经 `D1–D6` 接入回路；
- **3 支小队**：红队 T1、绿队 T3 锚定出口 A，蓝队 T2 锚定出口 B。

## 核心规则（与 REQUEST.md 逐条对应）

1. **进入记录 ≠ 可撤离路径。** 每队的安全绳是自己移动时逐边铺设的台账（`Team.Rope`）。
   撤离判定 `AnalyzeEscape` 只在**本队绳边集合**上做 BFS；地图上存在但没有本队绳段的边
   （回路另一侧、别队绳段、备用路线）一律不算现成绳链。
   `fixtures/sample.json` 的公开参考值被固化为测试：绳链 `exit→hall→room`，
   关闭 `exit–hall` 门后，即使 `otherMapRouteExists=true`，`expectedRopeEscape=false`。
2. **关门即时重算。** 教员关闭任一樘门后，快照中的每队判定立即重算：
   - `ok`：绳链（且链上各门当前开启）可达某个出口，给出完整绳链路线；
   - `blocked`：绳链拓扑连着出口，但被关闭的门切断；列出阻断门、生成中文原因，
     并沿最短绳链路径找到第一道闭门靠本队一侧的节点作为“退回集结点”；
   - `no_rope`：绳链本身不连出口（只有进入记录）。
   页面撤离卡片、地图队标上的红色 `!` 徽章、红色门徽标共同解释“每个受影响小队为何需要退回”。
3. **搜索来源绑定轮次与队伍。** 标记身份是三元组 `(Round, RoomID, TeamID)`；
   一队退回已搜房间或离开，不删除任何他队记录；`UndoMark` 只删除该队在该房间的这一条来源。
4. **重置轮次不携带旧标记。** `ResetRound` 使轮次 +1，门恢复全开，小队回到锚定出口，
   绳链台账与全部标记清空；新一轮标记带新轮号。
5. **交叉小队可区分。** `BuildCrossings` 两两比对绳边集合与绳端点，
   页面在共用段显示“交叉”徽标并在侧栏列出共用边；每队撤离只认自己的绳链，
   即使两队共用同一段走廊，关门影响也分别归因。

## HTTP API（JSON）

| 方法 | 路径 | 请求体 | 说明 |
| --- | --- | --- | --- |
| GET | `/api/state` | — | 完整快照：场景几何、轮次、门态、小队/绳链、标记、撤离判定、交叉、日志 |
| POST | `/api/move` | `{"teamId":"team-1","nodeId":"C_W"}` | 移动到相邻节点并铺一段绳；关门/不相邻返回 400 规则错误 |
| POST | `/api/mark` | `{"teamId":"team-1","roomId":"R4"}` | 小队必须当前在该房间；同来源幂等 |
| POST | `/api/undo-mark` | `{"teamId":"team-1","roomId":"R4"}` | 仅撤回该队该房间本轮标记 |
| POST | `/api/door` | `{"edgeId":"DA","closed":true}` | 教员开关门，返回重算后的快照 |
| POST | `/api/reset` | `{}` | 开始新一轮 |

所有动作响应与 `GET /api/state` 结构相同，前端直接整体重绘。静态页面由嵌入的 `web/` 提供。

## 目录结构

```
cmd/drill-server/main.go      # 入口：装配 Store + API + 内嵌前端，监听 127.0.0.1
internal/drill/
  scenario.go                  # 图/场景类型、校验、索引
  scenario_default.go          # 双出口 + 回路走廊 + 6 房间 + 8 门材料
  store.go                     # 并发安全状态机：移动/标记/撤回/关门/重置、视图 DTO
  escape.go                    # 绳链 BFS、关门阻断解释、退回点、交叉检测、普通图对照
  drill_test.go                # 公开 fixture 对照、关门重算、门规、非法移动、空绳链
  crossing_marks_test.go       # 交叉换房+双关门剧本、来源三元组、重置清零、轮次门态
internal/api/server.go         # net/http JSON 路由与静态托管
internal/api/server_test.go    # httptest 接口流程 + 内嵌前端测试
web/
  web.go                       # //go:embed 三件套
  index.html styles.css app.js # SVG 地图、面板、交互、演示脚本（原生 JS）
fixtures/sample.json           # 公开算法约定（被 Go 测试读取对照）
tools/                         # 任务自带的材料检查/预览脚本（未改动）
```

## 测试与检查

```bash
go test ./... -count=1        # 14 个 Go 测试：撤离可达性、搜索来源、交叉、重置、HTTP
node --check web/app.js        # 前端脚本语法
node tools/check-materials.mjs # 输入材料自检
```

测试覆盖的关键断言包括：

- `TestPublicSampleFixtureRopeRule`：复现 `fixtures/sample.json`，关门后绳链不可撤离，
  而普通地图经备用路线仍可达（证明“地图路线 ≠ 绳链”）；
- `TestCrossingTeamsSwapAndDualDoorClosure`：完整交叉换房剧本，4 条来源记录、
  共用 `E_B2/D4/D5`、关 DA 只阻断 T1（退回 C_W）、关 DB 只阻断 T2（退回 C_E），
  解释文本分别点名门与队伍，重置后全部清空；
- `TestSearchMarksBoundToTeamAndRound`：同房间多队来源、退回不清除、撤回只删本队、
  重置后新轮标记不携带旧轮；
- `TestEmbeddedFrontendServed` / `TestStaticFrontendServed`：接口与嵌入页面可服务。

## 浏览器操作速查

- 点击右侧小队卡片或图上队标选择小队；按 `1/2/3` 快速切换。
- 选中后，图上绿色脉冲环是可移动的相邻节点（红色虚线环表示相邻但门关闭）；
  点击节点即移动并铺绳。
- 点击图上门徽标或右侧“关闭门/开启门”由教员改变门态。
- 小队位于房间内时，用“标记当前房间已搜”登记来源；每条标记上的 `×` 只撤回该队来源。
- 受影响队标出现红色 `!`，右侧撤离卡片给出原因、绳链路线/阻断门与退回节点。
