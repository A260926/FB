# 离线同传控制台 · 六译员席位接力通道切换

Go 标准库服务 + 浏览器原生页面（WebAudio / ES Module / fetch），供会议培训室模拟六个译员席位的接力同传。
不接任何会议平台、不下载任何外部资源：页面用不同频率的提示音代替音频，所有路由、环路、冲突、上下线状态由 Go 服务保存。

- 六个席位（语言码与频率，便于听辨）：

| 标识 | 席位 | 语言 | 提示音频率 |
|---|---|---|---|
| `floor` | 会场原声 | 发言原声 | **196.0 Hz**（G3，基准低音） |
| `en` | 1号译席 | 英语 EN | **329.63 Hz**（E4） |
| `ja` | 2号译席 | 日语 JA | **392.00 Hz**（G4） |
| `fr` | 3号译席 | 法语 FR | **440.00 Hz**（A4） |
| `de` | 4号译席 | 德语 DE | **523.25 Hz**（C5） |
| `ru` | 5号译席 | 俄语 RU | **587.33 Hz**（D5） |
| `es` | 6号译席 | 西班牙语 ES | **659.25 Hz**（E5） |

## 快速开始

需要 Go 1.22+（仅标准库，无 `go get` 依赖）。

```bash
bash scripts/run.sh                 # 等价于 go run . -addr 127.0.0.1:8080 -data data
# 或：
go run .                            # 默认 127.0.0.1:8080，可用 -addr / -data / PORT / CONSOLE_ADDR 调整
```

浏览器打开 <http://127.0.0.1:8080>：

1. 点右上角/听音台的 **「🔊 启用声音」**（浏览器要求用户手势后才能播放音频）。
2. 在任意席位卡片点 **「🎧 监听本席耳机」**，即可听到该席位**当前实际通路**的提示音。
3. 在卡片「输入源」下拉里换源 → 右侧草稿面板出现修改 → **「提交整个方案」**。
4. 右侧 **「完整演示剧本」** 点 **「执行下一步」**（或「自动连播」），15 个受控消息步骤会自动完成下面的完整听辨路径；
   每一步的请求/响应顺序都打印在剧本日志和页面底部「服务端消息顺序」中。

> 沙箱/受限环境若提示 `listen ... bind: operation not permitted`，是当前运行环境禁止本地端口绑定；
> 在你自己的终端直接运行 `bash scripts/run.sh` 即可（或在设置中允许 `sandbox.network.allowLocalBinding`）。
> 本仓库的 `go test` 走进程内 HTTP 调用，不依赖端口绑定。

## 一条可以实际听辨的完整演示路径

剧本每一步都对应真实 HTTP 消息（命令行版见 `scripts/demo-sequence.sh`，断言全部通过）：

| # | 消息顺序（受控） | 页面/听觉结果 |
|---|---|---|
| 0 | `POST /api/reset`；监听 `ja` | 听到**原声 196 Hz**（基准） |
| 1 | `POST /api/plans` base=r1：`ja→en` | JA 耳机原子切换为 **EN 329.63 Hz**，旧音立即切断、无叠音 |
| 2 | `POST /api/plans` base=r2：`en→ja, ja→en` | **422 整单拒绝**，报出完整环路 `en → ja → en`；版本仍 r2，JA 继续听 329.63 Hz |
| 3 | `POST /api/plans`：`en→de, de→fr, fr→en` | **422**，环路 `[en,de,fr,en]` 与 `fixtures/sample.json` 的 `expectedCycle` 完全一致 |
| 4 | `POST /api/host {active:true}` | 主持人插话：**全部监听临时回到 196 Hz**，图中配置边变琥珀虚线 |
| 5 | 插话中 `POST /api/plans` base=r2：`ja→fr` | 方案保存为 r3（配置 JA←FR 440 Hz），但听觉仍是 196 Hz（覆盖优先） |
| 6 | `POST /api/host {active:false}` | 插话结束，JA 听到 **FR 440 Hz**——恢复的是插话期间提交的**当前通道**，不是旧 EN |
| 7 | `POST /api/plans` base=r3：`ja→en, fr→ja`；监听切到 `fr` | 链路 `原声→EN(330)→JA(392)→FR`；FR 耳机听到即时上游 **JA 392 Hz** |
| 8 | `POST /api/presence {en,offline}` | EN 下线：直接依赖 JA、间接依赖 FR 的生效路由整组退回 `floor`（r5），生成回退记录；FR 听到 **196 Hz** |
| 9 | `POST /api/presence {en,online:true}` | EN 重新上线：路由保持 `floor`、版本不推进，**旧接力没有偷偷恢复**；仍是 196 Hz |
| 10 | `POST /api/plans` base=r5：恢复 `ja→en, fr→ja` | 显式恢复后 FR 回到 **392 Hz** |
| 11 | `POST /api/reset`；冲突实验室打开，监听 `de` | 两名译员 A/B 各持基于 r1 的草稿：A 改 `de→en`，B 改 `de→ja` |
| 12 | A：`POST /api/plans base=1 de→en` | 200 → r2；DE 听到 **EN 329.63 Hz** |
| 13 | B：`POST /api/plans base=1 de→ja` | **409 revision-conflict**，带回 currentRevision=r2 与当前 state；B 的草稿选择 `de→ja` 在冲突面板/实验室中**原样保留**，路由未被污染 |
| 14 | B：以 r2 为基线保留自己的选择重提 `de→ja` | 200 → r3；DE 听到 **JA 392 Hz**，演示闭环 |

听辨要点：196（原声）→ 329.6（EN 接力）→ 环拒绝时声音不变 → 插话压回 196 → 插话中换源后结束听到 440（FR）
→ 链上 392（JA）→ 下线级联 196 → 上线仍 196 → 显式恢复 392 → 冲突解决后 392。每次换源都是单振荡器原子替换。

## 四条切换行为的实现位置

1. **成环必须在提交整单前指出完整环路、原通路继续**
   - 前端 `web/routing-core.js` 的 `findCycles()` 在提交前对“当前路由 + 草稿全部修改”的候选图枚举全部简单环路
     （规范化起点、末尾重复闭合点，输出如 `["en","de","fr","en"]`），有环则不发送并在红色告警中列出每条完整环路。
   - 服务端 `domain.go: FindCycles` 在 `Store.SubmitPlan` 中对同一候选图做权威校验；命中返回 **422 `cycle-detected`**
     与 `cycles`，**不修改路由、不推进 revision**，并写 `plan.rejected_cycle` 事件。页面也会展示服务端返回的环路。
2. **换源不得听到新旧叠音**
   - 服务端整单在互斥锁内原子替换 `Routes`（map 一次性换入），快照深拷贝，不存在半套方案。
   - 浏览器 `web/app.js` 的 `AudioEngine.replace()`：同一监听点通道变化时，先在同一 `AudioContext` 时间片
     `osc.stop()` 并断开旧增益支路，再创建新振荡器；频率不变则不重启。新音 25ms 淡入仅为防爆音，旧音无淡出交叠。
3. **下线使直接/间接依赖者退回原声；重新上线不自动恢复**
   - `Store.SetPresence(false)` 用 `DependentsOf()` 沿路由指针求全部传递依赖，把它们的生效源整组改写为 `floor`，
     推进方案版本并保存 `FallbackRecord`（含每条 `from→floor`，供显式恢复）。
   - `SetPresence(true)` 只翻转在线标志与事件，**不触碰路由**；恢复旧接力只能由操作员用回退记录中的边显式提交
     （剧本第 10 步）。页面通路图/卡片/回退记录会说明原因。
4. **两人同改一席：过时方案明确拒绝且草稿保留**
   - 每个方案带 `baseRevision`；`SubmitPlan` 在锁内做 CAS，不匹配返回 **409 `revision-conflict`** 及
     `currentRevision` 和完整最新 `state`。并发同基点 10 提交恰好 1 个成功（见测试）。
   - 前端草稿对象 `draft.edits/baseRevision` 在 409 时**不被响应覆盖**；冲突框说明并提供
     「保留我的草稿，基于最新版本合并」（rebase 只移动基线、保留 edits），随后可再次提交。
     同一页面的「冲突实验室」用两条真实有序请求模拟 A/B 两名译员；两个浏览器标签页各自输入操作员名也可直接复现。

另外，**主持人插话**是独立的临时覆盖层（`HostState`，不改正文路由、不推进方案版本）：
解析优先级为 `本席离线 > 主持人插话(floor) > 配置路由`；结束后解析自然回到当前 `Routes`，
所以插话期间提交的换源会在结束后生效为“恢复的通道”。

## HTTP API（均为 JSON）

| 方法路径 | 说明 |
|---|---|
| `GET /api/state` | 完整状态：`revision`（方案版本，CAS 用）、`seq`（消息序号）、`seats`（含频率/在线）、`floor`、`routes`（已生效方案）、`host`、`fallbacks`、`resolved`（每席实际听到的通道/频率/原因）、`events`（最近消息顺序） |
| `GET /api/events?after=N` | 序号大于 N 的事件 |
| `POST /api/plans` | 提交整单方案：`{operator, baseRevision, changes:[{seat,source}], note?}`；成功 200 返回新 state；版本过期 409；成环 422（带 `cycles`）；参数错误 400 |
| `POST /api/presence` | `{seat, online, operator}` 模拟上/下线；下线触发传递级联回退 |
| `POST /api/host` | `{active, operator}` 开始/结束主持人插话 |
| `POST /api/reset` | 恢复初始环境（演示/测试用） |
| `GET /`、`/app.js`、`/routing-core.js`、`/styles.css`、`/favicon.svg` | embed 打包的控制台页面 |

持久化：`data/state.json`（原子临时文件 + rename）保存已生效方案、在线状态、插话状态、回退记录与事件；
`data/audit.jsonl` 是只增的事件审计流（每条一行 JSON）。删除 `data/` 即恢复全新环境。

## 目录结构

```
go.mod                  模块定义（无第三方依赖）
main.go                 入口：flag/环境变量、embed、优雅关闭
domain.go               席位元数据、环路枚举、传递依赖、实际通路解析、深拷贝
store.go                互斥锁状态机、CAS 提交、下线级联、主持人、持久化/审计
api.go                  net/http 路由、JSON、访问日志、恢复中间件、embed 静态服务
main_test.go            10 个有序场景测试（进程内 HTTP，无需端口）
web/index.html          控制台页面骨架
web/styles.css          深色机房主题样式
web/app.js              渲染、WebAudio 原子换音、草稿/冲突、15 步剧本、冲突实验室
web/routing-core.js     纯路由算法（浏览器与 Node 校验共用，与 Go 同语义）
tools/check-routing.mjs Node 校验路由算法 + fixtures 参考环路
tools/check-materials.mjs 任务输入材料自检（原有）
tools/preview.mjs       输入材料预览页（原有，Node 启动）
scripts/run.sh          启动服务
scripts/check.sh        一键自检：gofmt/vet/build/go test/JS 语法/Node 校验
scripts/demo-sequence.sh  15 步 curl 有序消息 + 断言
scripts/smoke.sh        构建并临时端口启动做 HTTP 冒烟（需要允许本地绑定）
fixtures/sample.json    公开合成输入与参考环路 [en,de,fr,en]
```

## 自检

```bash
bash scripts/check.sh
# 或分步：
go test ./... -count=1
node tools/check-routing.mjs
node --check web/app.js
```

`go test` 覆盖：初始状态与静态资源、fixture 参考环路、双向环/双环/自环拒绝且旧路保持、
插话期间换源与结束恢复顺序、下线级联与上线不恢复+显式恢复、409 冲突与 rebase、
10 并发同基点恰好一个成功、落盘重开、reset、增量事件。

命令行复现演示（两个终端）：

```bash
bash scripts/run.sh                 # 终端 1
bash scripts/demo-sequence.sh      # 终端 2：打印每步状态码与断言
```

## 与任务输入材料的关系

`REQUEST.md` 为完整需求；`fixtures/sample.json` 是公开合成最小输入，其
`sources/proposal/expectedCycle` 约定被本实现的环路算法与测试直接采用
（语言码 `en/fr/de` + `floor`，环路输出带闭合重复点）。
`tools/preview.mjs` 仍是原输入材料查阅页（默认 127.0.0.1:8080，可用 `PORT` 改端口；
若与本服务端口冲突，给其中一个换端口即可）。
