# 电梯群控课程演示 · 承诺停站与方向集选

两台虚拟轿厢服务八层的楼宇自动化课程演示。学生在页面提交上行/下行厅呼、在轿厢内选择目的层，
观察群控如何分配请求；引擎用**明确的逻辑步**推进开门、上下客、关门与逐层移动，并给出逐步中文解释。
后端仅使用 **Go 标准库**，前端为**原生 JavaScript + CSS（无框架、无构建）**，不接任何设备、不做预约业务。

## 快速开始

```bash
go run .
# 打开 http://127.0.0.1:8080
# 可用环境变量覆盖监听地址：HOST=0.0.0.0 PORT=9000 go run .
```

- 页面入口：`web/index.html`（由 Go 通过 `embed` 内嵌，`go run .` 或编译后的二进制都能直接提供）。
- 健康检查：`GET /api/health`；全量状态：`GET /api/state`。
- 所有操作走 `POST /api/action`（JSON Action），服务端串行化会话状态。
- 离线回放：`go run . replay web/replays/reverse_same_floor.json`
- 批量校验全部场景：`go run . replays web/replays`
- 运行测试：`go test ./...`（领域不变量、三个场景的全部断言、回放确定性、HTTP 路由）。

> 本仓库保留了任务最初的输入材料（`REQUEST.md`、`fixtures/sample.json`、`materials.json`、
> `tools/check-materials.mjs`、`tools/preview.mjs` 与根目录 `index.html` 材料查阅页）。
> `node tools/check-materials.mjs` 仍可校验材料；`node tools/preview.mjs` 是原始材料预览器（默认 8080）。
> 教学应用本身由 `go run .` 在 8080 提供（若与材料预览器同时运行，请用 `PORT` 错开）。

## 课堂使用流程

1. 在**楼宇示意**的每层行点击 `▲/▼`，或用“快捷呼梯”提交厅呼；楼层行的彩色芯片显示
   `请求ID 方向 → 归属轿厢`，等待中的请求可直接点 `×` 撤销。
2. 点击顶部 **⏭ 下一步** 推进一个逻辑步（也可 **▶ 自动运行** 每 ~0.95s 一步）。
   每一步只让每台轿厢完成一个微动作：`逐层移动一格` → `到站` → `开门` → `上下客服务` → `关门`。
3. 轿厢开门并完成登乘后，乘客处于“待选层”状态，轿厢选层盘的目的层按钮变为可点；
   学生点击目标楼层登记轿内目的层，之后才会进入关门步。
4. 右侧**调度视图**实时显示每个厅呼的归属轿厢、状态与归属轨迹，以及每台轿厢的
   **承诺停站序列**（含来源 `厅:Hx / 轿:Py`、临近锁定 🔒、取消保留标记）、轿内乘客和救援状态。
5. 底部**逐步解释**按逻辑流水展示调度、承诺、移动、门、服务、取消、故障、救援等事件。
6. 顶部三个教学场景按钮会加载带内联断言的脚本并自动播放，右侧“场景验证点”逐条显示 ✓/✗；
   播放中可用“单帧/暂停/退出回放”，任何手动操作都会接管会话。
7. **💾 保存回放** 下载当前会话的完整 Action 脚本（含每一个 step）；**📂 加载回放** 可重现相同步序。

## 必须被引擎强制的四条领域规则

1. **承诺不回头**：每台轿厢维护一条“当前方向腿”的有序承诺停站 `Car.Committed`。
   新请求只有在与当前腿同方向且位于前方射线时才按顺序插入（或与同层停站合并），
   **不会改变 `Car.Dir`、不会重排既有承诺、不会让已承诺的前方停站瞬间掉头**。
   反向/后方请求留在工作池中，等当前腿完成后由下一方向腿扫描服务。
2. **取消有边界**：`cancel_hall` 只接受 `waiting`（尚未登乘）的厅呼；已登乘请求返回 400，
   其关联乘客的 `Destination` 绝不删除。取消时若停站距当前层 >1 层，移除该厅呼来源与空停站；
   若已临近（沿方向相距 ≤1 层或已到站），停站进入**承诺锁定**：请求撤销、归属释放，
   但承诺停站保留并仍执行开门作业（空停站会在解释中明确说明）。
3. **同层反向等待**：停站的服务方向取当前腿方向；`serveStop` 只登乘
   `Floor==停站层 && Dir==停站方向 && OwnerCar==本轿` 的等待厅呼。
   同层反向厅呼保持 `waiting` 并写入解释，直到某条对应方向腿在该层开门才被消除。
4. **故障与救援分离**：`fault_car` 后故障轿厢的活跃承诺清空、旧序列冻结为 `frozen_committed`；
   其上所有 `onboard` 乘客立即变为 `rescue_pending`（目的层保留）；
   故障轿厢名下尚未登乘的厅呼释放并由 `dispatchAll` 重新分配给健康轿厢。
   乘客**不会被直接移动到另一台轿厢**；`rescue_begin` 启动独立救援状态机，
   随后的三个 `step` 依次推进“响应平层 → 应急开门 → 疏散完成（rescued）”。

### 调度分配（确定性）

`chooseCar` 对每台健康轿厢计算“逻辑步代价”并取最小，同代价按 A、B 固定顺序：

- 层级 0：可并入当前方向腿（同向且在前方）——代价 = 楼层距离 + 匹配停站开门/服务 2 步，
  并加上候选停站之前既有承诺停站的完整作业周期（每个 +3）；
- 层级 1：轿厢待机且呼梯方向就是从当前层出发的扫描方向——代价 = 距离 + 2；
- 层级 2：需要走完当前腿/换向/转场——对承诺前缀与后续交替方向扫描做纯读模拟，
  累计移动、非匹配停站周期（+3）、匹配停站（+2）与换向开销（每次 +2）。
  换向路径因错误方向停站与换向开销自然代价更高，实现方向亲和分配。

无随机数、无地图外部状态；同一 Action 序列在任意机器上产生完全相同的状态指纹与解释。

## 三个内置场景（`web/replays/*.json`，由 `tools/gen-replays.mjs` 生成）

| 文件 | 场景 | 关键断言 |
| --- | --- | --- |
| `reverse_same_floor.json` | ① 同层反向呼叫（A@4、B@1；4F 先后上/下呼 H1/H2） | H1/H2 归属 A；上行停站后 H2 仍 waiting；A 先送 P1 到 7F，换向 4F 下行才接 H2→P2→2F；承诺序列 `[4↑]→[4↑,7↑]→[7]→[4↓]→[4↓,2↓]` |
| `near_stop_cancel.json` | ② 临近停站取消（与 `fixtures/sample.json` 同构：A@3、承诺 `[5,7]`、P1 目的 7） | 3→4 后取消 5F 的 H2：H2 cancelled 且归属释放；`P1.destination=7` 不变；5F 承诺锁定保留 `[5,7]`，车仍到 5F 完成空停站，再送 P1 到 7F |
| `loaded_fault.json` | ③ 载客故障与救援（A 载 P1@6，持有 H2@6↑、H3@7↑） | 故障后 P1=`rescue_pending`→`rescued` 且目的 6 保留、仍属 A；A 承诺清空、冻结 `[6,7]`；H2/H3 改归 B；救援三步行进；B 先在 6F 下行过滤 H2（反向不接），换向上行依次接 H2→P2→8F、H3→P3→8F |

每个回放是 `{format, id, title, frames[]}`：帧要么是 `{action: Action}`（与在线 API 同一条 `Apply` 路径），
要么是 `{check: Check, note}`（内联断言）。Go 的 `RunDoc` 与浏览器 `app.js` 各有一份等价求值器，
支持 `request_owner / request_status / passenger_status / passenger_destination /
car_committed / car_committed_stops / car_mode / car_floor / car_door / car_faulted /
car_rescue_stage / car_frozen_committed / log_contains / all_requests_owned`。

## 保存回放与重现

- 页面“💾 保存回放”调用 `GET /api/script` 取得会话期间**所有成功 Action**（含 `step`、场景帧、手动操作），
  下载为 `elevator-replay-*.json`（`format: elevator-replay/v1`）。
- “📂 加载回放”读取该文件并由播放器逐帧执行；`go run . replay <file>` 可在命令行打印完整逐步解释与检查结果，
  失败的断言会使进程退出码非零，可用于课堂脚本或 CI。
- `internal/elevator/engine_test.go` 中的 `TestReplayDeterminism` 对三个场景各运行两次并比较
  `Engine.Signature()`（车辆/请求/乘客/日志的稳定 JSON 指纹）；`TestSavedSessionScriptReplays`
  验证“保存的纯 Action 脚本”重放后指纹与原会话一致。

## 目录结构

```
main.go                 # Go 标准库 HTTP 服务、embed web/、replay CLI 子命令
main_test.go            # HTTP 路由 / 静态资源 / replay-run 端点测试（httptest，不占端口）
go.mod                  # module elevator-demo，无第三方依赖
internal/elevator/
  model.go              # 领域类型：Car/Stop/HallRequest/Passenger/Rescue/Action/LogEntry
  engine.go             # 确定性引擎：Apply、命令处理、单步状态机、门/服务/取消/故障/救援
  route.go              # 承诺序列插入、下一腿扫描规划、确定性调度代价模拟
  replay.go             # 回放文档、帧、Check 求值器、指纹
  engine_test.go        # 规则不变量 + 三场景断言 + 回放确定性 + fixture 语义测试
web/
  index.html            # 学生呼梯页 / 调度视图 / 逐步解释 / 回放控制（单页）
  styles.css            # 课堂大屏样式、楼层与轿厢动画、状态标签
  app.js                # 原生 JS：API 客户端、渲染、回放播放器、浏览器端检查求值
  replays/*.json        # 三个教学场景（含内联断言），由 tools/gen-replays.mjs 生成
tools/
  gen-replays.mjs       # 场景回放生成器（node tools/gen-replays.mjs 重新生成）
  check-materials.mjs   # 原始输入材料校验（保留）
  preview.mjs           # 原始材料预览器（保留）
fixtures/sample.json    # 公开合成样例，被 TestFixtureSampleSemantics 覆盖
```

## 测试与校验

```bash
go test ./...                 # 全部 Go 测试（含 134 条场景内联断言）
go vet ./...
gofmt -l .                    # 应为空
node --check web/app.js       # 前端语法检查
node tools/check-materials.mjs
node tools/gen-replays.mjs    # 重新生成 web/replays/*.json
go run . replays web/replays  # 命令行逐条校验场景断言
```

实现不依赖任何外部服务、数据库或第三方 Go/JS 包；所有时间推进都由显式 `step` 命令驱动，
因此同一份回放脚本在任何环境下都会重现相同的逻辑步序与解释文本。
