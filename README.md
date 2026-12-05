# 多轮口试追问覆盖控制台（Go 标准库 + 原生 JavaScript）

职业培训口试的现场追问控制台：问题卡组成可编辑的追问图，每张卡指向可追问的下一张卡与它能覆盖的能力点；教员在现场选择分支、登记回答中已出现的证据；大屏只显示当前问题。**不做题库搜索，不做自动打分。**

- 后端：Go 标准库（`net/http`、`embed`、`encoding/json`），领域逻辑全部在 `internal/exam`，无第三方依赖。
- 前端：原生 JavaScript + CSS，无构建步骤、无 npm 依赖；四个页面：教员控制台、大屏、回合回看、问题图编辑。
- 内置 **12 张卡 / 6 个能力点** 的机电设备运维口试演示图（`data/demo_graph.json`）。

## 快速开始

```bash
make run            # 等价于 go run .，默认监听 127.0.0.1:8080
# 或：go run .
# 自定义端口/地址/数据目录：
ADDR=127.0.0.1:9090 DATA_DIR=./data go run .
# 也可用 PORT=9090（ADDR 未设置时）
```

打开：

| 页面 | 地址 | 用途 |
| --- | --- | --- |
| 教员控制台 | http://127.0.0.1:8080/ | 当前题、计时、证据登记、分支选择、覆盖看板、预算与方案、路径退回、会话管理 |
| 大屏 | http://127.0.0.1:8080/screen.html | 只显示当前问题（题面+标题+卡号），每秒同步；从控制台点「🖥️ 大屏」自动带上会话 |
| 回合回看 | http://127.0.0.1:8080/replay.html | 全部回合（含已放弃分支）时间线、证据来去、事件流、自动播放 |
| 问题图编辑 | http://127.0.0.1:8080/edit.html | 增删改卡片/分支/能力点/预计耗时/等价组，保存后对新会话生效，可导入导出 JSON、一键恢复十二卡 |

控制台首次打开会自动创建一个默认会话（预算取图的 `suggestedBudgetSec=1200`）。顶栏「📁 会话管理」可新建会话（学员姓名+预算分钟）、继续任意已保存会话。

> 沙箱环境提示：在本任务的受限沙箱里 `bind()` 本地端口被禁止（`operation not permitted`），因此服务未能在沙箱内常驻；handler 全链路已由 `go test`（`httptest.NewRecorder`，不占端口）和前端冒烟覆盖。在正常终端执行 `make run` 即可。

## 领域规则（与题目要求逐条对应）

### 1. 一张卡可覆盖两个能力点；等价追问不重复计数

- 每张卡声明 `covers: [能力点…]`，教员按学员实际回答勾选登记，**一次回答可同时给两个能力点提供证据**（演示开场卡 Q01 同时关联 `C_DOC 记录沟通` 与 `C_SAFE 安全规程`）。
- 覆盖是**能力点集合**：`CoverageReport.CoveredCount` 只统计有活动证据的不同能力点；同一能力点的多个确认来源只在看板里并列展示，不重复计数。
- 卡片可用 `equivGroup` 标记**等价追问组**（同组是同一能力、同一深度的不同情境问法）。当新登记的证据与同组已确认来源指向同一能力点时，该条证据标记 `equivDuplicate=true`，接口返回 `evidenceReport.equivDuplicates`，UI 显示「等价佐证·不计新增」；规划路线时也会注明等价去重，不把同组卡算作新增覆盖。
- 演示图中的等价对：`EQ-LOCKOUT` = Q07 挂牌上锁 ↔ Q09 配电箱检修安全；`EQ-EMERG` = Q08 触电处置 ↔ Q11 电气火灾。

### 2. 退回换分支：只撤回放弃路径独有的证据，共享来源保留

- 每次进入卡片生成一个 `Round`（回合），证据挂在回合上；所有证据记录**永不物理删除**，退回时把放弃路径上的证据置为 `active=false`（供回合回看追溯）。
- `Backtrack(targetRoundID/cardID)` 把活动路径截断到目标卡，目标之后的回合标记 `abandoned`；仅撤出来自被放弃回合的证据。
- 撤回后重新计算覆盖：某能力点若在保留回合上还有另一条已确认来源（例如 Q01 与 Q02 都确认了 `C_SAFE`，退回 Q01 放弃 Q02），覆盖保留——退回报告的 `keptSharedComps` 明确列出；而只存在于放弃路径的能力点进入 `removedCompIds`。
- 该语义与公开输入材料 `fixtures/sample.json` 完全一致：`skillA` 有 `q1/q3` 两来源、`skillB` 仅 `q3`，放弃 `q3` 后 `expectedCovered=["skillA"]`（有专门测试 `TestFixtureSampleSemantics`）。
- 控制台退回后弹出报告：撤回了哪些证据（来源卡/能力点/备注）、哪些覆盖移除、哪些共享覆盖保留。

### 3. 预计 vs 实际；剩余方案按实际已耗计算；超预算不拦截但明示

- 每张卡有 `estSec` 预计耗时；控制台进入卡片即开始秒表（可手动校正），选择分支/退回时把本回合实际秒数随动作提交。
- 预算口径 `UsedSec` = **所有回合**的实际用时之和（包括已放弃分支——时间真实花掉了）；当前卡取「已登记值与现场秒表读数的较大者」避免重复计算。`Remaining = Budget - Used`。
- 规划器 `BuildView` 从当前卡做有界 DFS 枚举简单路线，每条路线给出：预计总时长、相对当前覆盖的**新增能力点**（集合去重 + 等价说明）、是否 fits、`overSec` 超出秒数；排序为预算内优先。单分支按钮也带同样的预算/新增信息。
- **超预算仍然允许教员继续**：服务端动作不做任何预算拦截；预算面板变红显示超出多少，方案/分支卡标红并写明新增覆盖与超出时长，点击超预算路线照常前进。

### 4. 保存后从当前问题继续

- 每个动作后服务端自动把会话原子写入 `data/sessions/<id>.json`（临时文件 + rename）；「💾 保存会话」为显式落盘。
- 会话文件内嵌**建会时的问题图快照**，之后在编辑页改图不影响旧会话与回看。
- 服务重启后 `GET /api/sessions/{id}` 会从磁盘加载；控制台/大屏/回看都用 `?sid=<id>` 或同源 localStorage 绑定会话。`TestSaveResume` 验证了含退回在内的会话落盘与恢复（当前卡、活动证据、放弃回合、事件、图快照）。

## 十二卡演示图

能力点：`C_SAFE 安全规程`、`C_DIAG 故障诊断`、`C_OPS 设备操作`、`C_METER 测量仪器`、`C_EMERG 应急处置`、`C_DOC 记录沟通`。

| 卡 | 标题 | 预计(s) | 可覆盖 | 等价组 | 分支 |
| --- | --- | --- | --- | --- | --- |
| Q01 | 开场：日常点检与交接（起始卡） | 90 | DOC, SAFE | — | →Q02 电机电气点检；→Q03 突发停机 |
| Q02 | 电机启动前的检查项目 | 150 | OPS, SAFE | — | →Q04 异响过热；→Q09 配电箱检修安全 |
| Q03 | 产线电机突然停机的排查思路 | 180 | DIAG, OPS | — | →Q04 过热定位；→Q06 记录汇报 |
| Q04 | 过热跳闸：机械还是电气原因 | 210 | DIAG, METER | — | →Q05 仪表验证；→Q08 触电支线 |
| Q05 | 万用表与兆欧表的使用判读 | 180 | METER | — | →Q12 收尾 |
| Q06 | 故障记录与交接班沟通 | 120 | DOC | — | →Q12 |
| Q07 | 停电检修的挂牌上锁（LOTO） | 150 | SAFE | EQ-LOCKOUT | →Q10 送电前确认 |
| Q08 | 发现有人触电如何处置 | 150 | EMERG | EQ-EMERG | →Q11 电气火灾 |
| Q09 | 配电箱内检修的安全措施 | 150 | SAFE | EQ-LOCKOUT | →Q07 等价情境 |
| Q10 | 检修完成后送电前的确认 | 120 | SAFE, OPS | — | →Q12 |
| Q11 | 电气火灾的应急处置 | 150 | EMERG | EQ-EMERG | →Q12 |
| Q12 | 收尾：本次口试总结（终卡） | 120 | DOC, OPS | — | 无 |

图中含汇聚菱形（Q04 可由 Q02/Q03 到达；Q12 有四个入口）与两组等价追问，所有卡均从 Q01 可达，`Graph.Validate` 强制校验 id/引用/能力点/可达性。

### 推荐现场演示路径（约 6–8 分钟）

1. 控制台打开即 Q01：勾选 **记录沟通 + 安全规程** 两个证据，计时约 100s，选「展开：电机相关的电气点检」→ Q02。
2. Q02 登记 **设备操作 + 安全规程**（安全规程与 Q01 形成共享来源），实际约 170s。
3. 点路径上 Q01 的「↩ 退回到此卡」：弹窗显示撤回 Q02 的 2 条证据、`设备操作` 移除、`安全规程` 因 Q01 来源保留。
4. 从 Q01 改走 Q02 → Q09（配电箱安全）登记安全证据 → Q07（挂牌上锁）再登记安全：提示**等价追问不计新增**，看板安全规程显示 Q01/Q09/Q07 多个来源。
5. 观察中列预算面板与「剩余可问方案」：把预算设小（会话管理新建 15 分钟会话）或让实际用时超过预计，可看到 `Q07→Q10→Q12` 路线标出「超出 10s、新增 SAFE/OPS/DOC」；仍可点击继续。
6. 点「💾 保存会话」，打开「🎞️ 回合回看」浏览含放弃分支的完整回合；点「🖥️ 大屏」确认大屏只随当前题切换。
7. 「🛠️ 问题图编辑」改一张卡的题面/耗时或加一条分支并保存，回控制台「会话管理」新建会话即可看到新图；旧会话仍按快照继续。

也可以直接运行 API 黄金脚本（先 `make run`）：

```bash
bash scripts/demo-api.sh
```

## 测试

```bash
make test      # go test ./... -count=1
make smoke     # node scripts/frontend-smoke.mjs（零依赖 DOM 桩执行真实 web 脚本）
make materials # node tools/check-materials.mjs（任务输入材料检查，脚手架自带）
```

Go 测试重点（`internal/exam/engine_test.go`、`main_test.go`）：

- `TestSharedEvidenceWithdrawal`：Q01/Q02 共享 C_SAFE、Q02 独有 C_OPS；退回 Q01 后仅撤回 Q02 证据，C_SAFE 保留、C_OPS 移除，被撤记录保留为 inactive 供回看；并验证放弃路径真实用时计入预算。
- `TestFixtureSampleSemantics`：用 `fixtures/sample.json` 的最小图复现公开参考值 `expectedCovered=["skillA"]`。
- `TestEquivalentFollowUpDedup`：EQ-LOCKOUT（Q09→Q07）与 EQ-EMERG（Q08→Q11）两组等价卡只计一个覆盖点、保留双来源、登记响应给出等价伙伴；规划路线不把等价能力点算新增并给出说明。
- `TestBranchBudget`：实际已耗 520s / 剩余 380s；`Q07+Q10+Q12=390s` 路线 `overSec=10` 且列出新增 C_SAFE/C_OPS/C_DOC；总预算超支时所有方案报告超出且 `Advance` 不被拦截。
- `TestSaveResume` / `TestGraphStoreEditReset` / `TestHTTPEndToEnd`：落盘恢复、跨 server 实例加载、图编辑校验与重置、静态资源与全部 API。

前端冒烟（`scripts/frontend-smoke.mjs`）用 Node `vm` + 最小 DOM 桩加载真实 `web/*.js` 与 `testdata/frontend/*.json`（由真实引擎导出的 golden 视图），断言四个页面渲染、分支/退回/会话管理/图编辑交互共 46 项；开发中它已抓出并帮助修复了 3 个真实前端缺陷（编辑页未定义 `$`、退回报告 `compName` 命名遮蔽导致递归、回看状态标签 `||` 优先级截断模板）。

## HTTP API

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/health` | 健康检查与卡数 |
| GET | `/api/graph` | 当前问题图（编辑覆盖文件优先，否则内置十二卡） |
| PUT | `/api/graph` | 校验并保存编辑后的图（失败 400 + 多行错误） |
| POST | `/api/graph/reset` | 删除覆盖文件，恢复内置演示图 |
| GET | `/api/sessions` | 已保存会话列表（按更新时间倒序） |
| POST | `/api/sessions` | 新建会话，body `{"candidate":"…","budgetSec":1200}`（可空） |
| GET | `/api/sessions/{id}?liveSec=30` | 完整视图：会话/图快照/当前卡/路径/覆盖报告/预算/分支/方案 |
| POST | `/api/sessions/{id}/action` | 动作：`evidence` / `advance` / `back` / `record-time`（见下） |
| POST | `/api/sessions/{id}/save` | 显式保存 |

动作 body 示例：

```jsonc
// 登记证据（可两个能力点）
{"op":"evidence","compIds":["C_DOC","C_SAFE"],"note":"学员原话…"}
// 沿分支前进；actualSec 是离开卡的实际用时
{"op":"advance","to":"Q02","actualSec":100,"liveSec":100}
// 退回到路径上某回合（toRoundId 优先；或用 cardId 退回该卡最近回合）
{"op":"back","toRoundId":"r-xxxx","currentActualSec":170,"liveSec":170}
// 仅同步当前卡计时
{"op":"record-time","actualSec":42}
```

动作响应为 `{"ok":true,"view":<View>,"evidenceReport":{…},"backtrackReport":{…}}`；错误为 `{"ok":false,"error":"…"}` 且 HTTP 4xx。

## 目录结构

```
main.go                     # HTTP 路由、embed 静态资源与演示图、JSON handler
internal/exam/
  model.go                  # Graph/Card/Edge/Competency/Session/Round/Evidence + 图校验
  coverage.go               # 证据登记、覆盖台账、等价去重、退回报告、预算与路线规划、View
  store.go                  # 会话 JSON 原子持久化、会话列表、图编辑覆盖存储
  engine_test.go            # 三大规则 + fixture 语义 + 保存恢复 + 图存储测试
main_test.go                # HTTP 端到端（Recorder，不监听端口）
web/                        # 控制台/大屏/回看/编辑 四个页面（原生 JS + CSS）
  common.js                 # API 客户端、转义/格式化、Toast/Modal
  console.js  screen.js  replay.js  edit.js
data/demo_graph.json        # 内置十二卡演示图（go:embed）
data/sessions/              # 运行时会话 JSON（.gitignore）
data/graph.edited.json      # 图编辑覆盖文件（运行时生成，.gitignore）
scripts/frontend-smoke.mjs  # 零依赖前端冒烟
scripts/demo-api.sh         # API 黄金路径演示
testdata/frontend/*.json    # 前端冒烟使用的引擎 golden 视图
fixtures/sample.json        # 任务公开合成样例（共享证据撤回的参考语义）
tools/                      # 任务材料检查/预览工具（脚手架保留）
```

## 设计边界

- 不做题库搜索、不做关键词匹配、不做自动打分/评级；覆盖只反映教员手动登记的证据。
- 预算是时间管理提示，不是硬门禁；任何分支在超预算时都可继续，代价与新增覆盖被明确呈现。
- 所有领域语义（覆盖集合、等价去重、撤回归属、预算口径、路线规划）都在 Go 引擎中实现并由测试锁定；JavaScript 只负责渲染与计时采集，避免双份逻辑漂移。
