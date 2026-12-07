# aria-live 播报调试台（语义合并 / 抢占恢复 / 内联错误抑制）

一个可操作的播报调试台：把**语义通知流**（`src/core.mjs` 的状态机、队列与合并原因）和**最终写入 `aria-live` 区域的文字**（页面 effects 落地记录 + 两个固定 live 节点）分开呈现。支持播放、单步、暂停、编辑序列，Node 服务把场景保存为本地 JSON。**零运行时依赖**：只用 Node 内置模块与浏览器原生 API；不接真实上传服务，不使用语音合成时长估算。

## 快速开始

```sh
sh taskcheck.sh        # 固定消费者 contract-consumer.mjs + test/task.test.mjs（TAP 汇总断言）

node server.mjs        # 启动服务，默认 http://127.0.0.1:4173/ （PORT=8080 node server.mjs 可改端口）
```

打开页面后：

1. 场景下拉选择 **Fixture 四通知完整演示** →「加载」→「▶ 播放」（或「⏭ 单步执行」逐步推进）。
2. 任何时刻可点 **🔔 播报结束（done \<utteranceId\>）** 人工确认当前段；「发送过期 done」可演示旧 `utteranceId` 的迟到 done 被忽略。
3. 在「序列编辑」里修改任意通知字段、增删/排序 `notify` / `focus` / `done` 步骤，然后「💾 保存场景到 Node 服务」。
4. 下方「模拟上传 / 表单校验」区可端到端演示 `aria-describedby` 内联错误与后台通知抑制。

> 说明：`taskcheck.sh` 中测试命令显式使用 `--test-reporter=tap`，因为脚本的汇总断言（`^# pass N$` 等）是 TAP 格式，而 Node 22+ 的默认 spec reporter 在重定向时也不再输出 `# pass` 行；临时日志路径改用 `${TMPDIR}` 下的模板，以兼容受限沙箱。检查内容本身（消费者、全部测试、fail/skipped 为 0）未改变。

## 目录结构

```
src/core.mjs          纯状态机：createAnnouncer() / send(state, event) -> { state, effects }
src/scene-store.mjs   场景 JSON 文件持久化（id 白名单、临时文件+rename）
server.mjs            http 服务：静态托管 public/、映射 /core.mjs 到 src/、/api/scenes
public/index.html     调试台页面（含固定 #live-polite / #live-assertive 节点与模拟表单）
public/app.js         前端：驱动 core、渲染队列/当前/原因/写入日志、播放引擎、场景 API、表单联动
public/styles.css     样式
fixtures/announcements.json  4 条合成模拟通知（输入契约见 INPUTS.md）
scenes/*.json         预置场景（fixture-demo、inline-suppress）与服务端保存的场景
test/task.test.mjs    29 个 node:test 用例
contract-consumer.mjs 固定最小 API 消费者（taskcheck 每次运行）
```

浏览器通过 `<script type="module" src="/app.js">` 加载，`app.js` `import ... from '/core.mjs'`，而 `/core.mjs` 由 `server.mjs` 直接映射到 `src/core.mjs` —— **Node 测试与浏览器页面使用同一份状态机**。

## 核心契约

### 通知 notice 字段

`id, entity, revision, kind(progress|success|error|info), text, priority(polite|assertive), at, source`；表单错误可选 `errorId`。

### API

- `createAnnouncer()` → 初始 `state`。
- `send(state, event)` → `{ state, effects }`；不修改入参（内部结构化克隆）。
- 事件：
  - `{ type:'notify', notice }`：携带完整通知。
  - `{ type:'done', utteranceId }`：模拟/人工确认某段播报结束。
  - `{ type:'focus', describedErrorIds: string[] }`：当前焦点控件经 `aria-describedby` 呈现的错误 id 列表（整体替换）。
- effect：
  - `{ type:'speak', id, utteranceId, text, priority }`：每次 speak 都有**新的** `utteranceId`。
  - `{ type:'interrupt', id }`：被抢占的当前通知 id。
  - `{ type:'suppress', id, errorId, reason }`：内联错误已呈现，不播报。

### 合并与调度规则（测试逐条覆盖）

1. 同 `entity` 以 `revision` 判断新旧：更高 revision 的 `progress` **取代尚未开始播放**的旧进度（队列原位替换，旧记录标 `superseded` 并写明原因）。
2. `success` / `error` 终态删除同实体**未播**的 `progress`（标 `terminal-removed`）；已经开始/播过的内容留在 `notices`/`records` 与 `plays` 历史中，不消失。
3. **不同 entity 永不合并**；文本相同也不去重（`b1` 与 `a1` 同为“处理中”、分属 upload-b/upload-a，各播一次，并留下 `same-text-different-entity` 轨迹）。
4. `assertive` 立即抢占正在播的 `polite`：产出 `interrupt{id}` 与新 `speak`。被打断的 polite 恢复时：
   - 同 entity 之后出现更高 revision 更新 → 只读最新状态（`resume-latest`，消费排队中的最新通知，不重复播）；
   - 没有更新 → 用新 `utteranceId` 从头重播一次（`resume-replay`）。
5. `done` 只在 `utteranceId === state.current.utteranceId` 时结束当前段并推进 `pump`（恢复优先，然后 FIFO 队列）；旧/迟到 `utteranceId` 的 done 记 `done-stale`，不结束新播报。
6. `source:'form'` 且 `kind:'error'` 且 `errorId` 命中最近 `focus.describedErrorIds` → `suppress`（即使它是 assertive，也不打断当前播报）。焦点变化**不回溯补播**已抑制版本；新 revision 作为新通知按当时焦点状态重新判定。

### 页面如何保证 ARIA 行为正确

- `#live-polite`（`aria-live="polite" aria-atomic="true"`）与 `#live-assertive`（`aria-live="assertive" aria-atomic="true"`）是初始 HTML 中的固定节点；所有渲染只更新其它面板，JS 从不删除/重建这两个区域，也不调用 `.focus()` 抢焦点。
- speak effect 按 priority 写入对应节点的 `textContent`；相同文本重播时用“清空 + 下一帧写回 + 写入代次 token”尽力制造 mutation。
- 页面不使用 `speechSynthesis`，也不按字数估算完成时间；`done` 只来自「播报结束」人工按钮或场景脚本里显式的 `done` 步骤。播放间隔下拉只是脚本步骤间的界面节奏。
- 另有「aria-live 写入记录」面板与两个最近写入镜像，把**语义层发生了什么**和**实际往区域写了什么**分开。

## 场景保存 API

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/health` | 健康检查 |
| GET | `/api/scenes` | 场景列表（id/name/updatedAt/stepCount） |
| POST | `/api/scenes` | 新建（body 可带合法 `id`，否则自动生成 `scene-<base36>`） |
| GET | `/api/scenes/:id` | 读取完整场景 |
| PUT | `/api/scenes/:id` |  upsert 保存（`{ name, description, steps }`） |
| DELETE | `/api/scenes/:id` | 删除 |

场景文件落在仓库 `scenes/<id>.json`；id 白名单 `^[a-z0-9][a-z0-9_-]{0,63}$`，服务端对静态路径做根目录收敛防穿越。预置 `fixture-demo`（4 通知 + 3 个显式 done）与 `inline-suppress`（focus→抑制→焦点离开→新 revision）。

## 测试覆盖

`test/task.test.mjs`（`node:test`，29 例）覆盖题目要求的六个方向：

- **多实体合并**：同文不同实体各播一次、队列 FIFO、高 revision 原位取代、迟到低 revision 丢弃；
- **抢占后恢复**：固定消费者同构场景、无更新重播（新 utteranceId）、有更新只读最新、完整 fixture 听觉顺序；
- **终态替换**：success 删除同实体未播 progress 且历史保留、assertive 错误终态清理队列；
- **迟到 done**：旧 utteranceId done 在抢占期间与完成后均被忽略；
- **内联错误抑制**：命中 describedErrorIds → suppress、焦点离开不补播、新 revision 可通知、未命中正常播、抑制优先于抢占、非 form 来源不抑制；
- **场景保存**：store 临时目录往返/持久化/删除/非法 id，以及不监听端口的 HTTP handler mock 测试（PUT/GET/LIST/404/400/health/`/core.mjs` 映射/DELETE）；
- 另有页面结构守卫（两个固定 live 节点、必需控件文案、app.js 不重建区域/不用语音合成/不估算时长、`$('id')` 引用与 HTML id 一一对应、server 模块可导入）。

## 真实读屏人工检查步骤

自动化只能证明状态机与写入意图；请在真实读屏上按以下步骤验收（页面内「真实读屏人工检查步骤与尚不能自动证明的范围」折叠区有同样内容）：

1. `node server.mjs`，浏览器打开 `http://127.0.0.1:4173/`，勾选「同步写入固定 aria-live 节点」。
2. 启动读屏：macOS VoiceOver（`Cmd+F5`，建议 Safari）；Windows NVDA（建议 Chrome/Edge）或 JAWS。
3. 加载 **Fixture 四通知完整演示**，先「单步」再「播放」；每段可用「播报结束」人工确认。
4. 预期：`a1`「处理中」被 `e1`「请选择格式」打断；`e1` 后听到 upload-a 最新状态 `a2`「处理完成」而非旧「处理中」；随后听到 `b1`「处理中」（同文不同实体，仍播报）。
5. 表单区不选格式点「提交校验」：焦点到格式下拉、内联错误由 `aria-describedby` 呈现；调试台 `e1` 为 suppressed、写入日志无 speak，读屏不应重复念该错误。
6. 点「把焦点移到中性输入框」后点「发送新 revision 错误通知」：应听到 revision 2 新文案；旧错误不补播。
7. DevTools Elements 中确认 `#live-polite` / `#live-assertive` 两个节点 id 全程不变；操作过程中焦点不被调试台抢走。

## 尚不能自动证明的范围

- 本环境无真实读屏软件；NVDA / JAWS / VoiceOver / TalkBack 对 `aria-live` 的实际朗读、打断与排队因引擎和浏览器组合而异，测试不覆盖真实语音输出。
- 浏览器没有可靠的读屏播报完成回调；done 全部来自人工按钮或显式场景事件，未用时长估算或 `speechSynthesis` 回调伪造完成。
- 相同文本重复写入同一 live 区域能否重新触发播报取决于浏览器/读屏的 mutation 判定；清空-写回只是尽力触发，需人工确认。
- 场景持久化为本地 JSON，无鉴权/多用户隔离；服务不连接真实上传。
- 未引入 jsdom / 浏览器自动化（依赖限定为内置模块与原生 API）；DOM 层通过结构断言、ID 交叉检查与 Node DOM-shim 冒烟验证，真实浏览器渲染与读屏行为需按上述人工步骤验收。
- 注：在本代理的 Seatbelt 沙箱内 `listen()` 绑定本地端口会被拒绝（`EPERM`），因此服务的端到端 HTTP 冒烟改用不监听端口的 handler mock 完成；在普通终端运行 `node server.mjs` 不受此限制。
