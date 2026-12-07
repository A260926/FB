# 双开关分组扫描输入 · 本地原型

面向“只能操作两个开关”的使用者：自动分组扫描树，**选择开关**确认当前高亮项（进入分组 / 提交短语），**返回开关**回到父组。鼠标按钮与键盘走同一个事件入口；Node 服务保存会话，刷新页面可继续当前组与提交历史。

- 只使用 **Node 内置模块**（`node:http` / `node:fs` / `node:stream` / `node:crypto` 等）与**浏览器原生能力**（ESM、Fetch、Pointer Events、`localStorage`、`requestAnimationFrame`），无任何第三方依赖、无构建步骤。
- 状态机只有一份：[`src/core.mjs`](src/core.mjs)，浏览器通过 `/core.mjs` 导入同一个 `getView` 做视图投影，服务端用同一个 `createScanner` / `dispatch` 处理事件，两端语义一致。
- 输入样例：[`fixtures/scanner.json`](fixtures/scanner.json)（稳定 id 的嵌套树、`scanMs=400`、`debounceMs=40`，含静态禁用节点 `door`）。

## 一、运行

要求 Node.js ≥ 22（开发验证使用 Node 22 与 Node 26；用到 `structuredClone`，需 Node ≥ 17）。

```sh
node server.mjs
# 可选：PORT=4173 SCANNER_STORE=/path/to/sessions.json node server.mjs
```

启动后打开 <http://127.0.0.1:4173/>。

- 会话默认保存在内存 `Map` 中，并同步落盘到 `$SCANNER_STORE` 或系统临时目录下的 `two-switch-scanner-sessions.json`；刷新页面（同一浏览器）凭 `X-Session-Id` / cookie 恢复。
- 若 4173 被占用：`PORT=别的端口 node server.mjs`。
- 也可以 `npm start`、`npm test`（等价于 `node --test test/task.test.mjs`）、`npm run check`（运行 `taskcheck.sh`）。

> 沙箱环境可能禁止监听本地端口（`listen EPERM`）；在你自己的终端里直接运行没有这个限制。

## 二、页面操作说明

页面从上到下、从左到右包含：当前层级面包屑与扫描列表、已输入文本与可撤销历史、两个大开关、**本次高亮变化与提交原因**日志、动态 enabled 面板。

### 两个开关

| 开关 | 鼠标 | 键盘 | 作用 |
| --- | --- | --- | --- |
| **选择 / SELECT**（绿色大按钮） | 在按钮上按下、松开（支持触摸/指针捕获） | `Space` / `Enter` / `→` / `J` | 高亮是分组 → 进入子层级并从首个可用项开始；高亮是叶子 → 提交短语一次，停留在本组继续扫描 |
| **返回 / BACK**（蓝色大按钮） | 同上 | `←` / `Esc` / `K` / `B` | 返回父组并恢复刚才进入的分组位置；在根层时不切换层级、**不清空已输入文本** |
| 撤销 | 「↶ 撤销最近一次」按钮 | `U` 或 `Ctrl/⌘+Z` | 只撤销最近一次已提交叶子，保留当前扫描位置，不引发新选择 |

鼠标与键盘最终都调用 `public/app.js` 里唯一的 `sendEvent(event)`，再 POST 到 `/api/events`；页面以约 `scanMs` 间隔产生 `tick` 事件驱动自动扫描（定时器只是事件来源之一，节奏判定全部在状态机内）。

### 两分钟完成两层选择（样例树）

1. 打开页面，根层自动高亮首个可用分组 **`daily`（日常用语）**，进度条显示距下一次扫描边界的时间。
2. 按一次**选择**（鼠标点绿色按钮后松开，或点按 `Space`）：进入 `daily`，高亮首个可用叶子 **「请给我水」(`water`)**；原因面板出现 `enter-group` 说明。
3. 再按一次**选择**：提交「请给我水」——上方“已输入文本”出现该短语，历史列表新增 `#1 water @…ms`，原因日志出现绿色 `commit` 条目，说明提交的 id/text 与“只提交一次”。
4. 按**返回**（`←` / `Esc`）：回到根层，高亮恢复到刚才进入的 `daily` 位置；已输入文本仍在。
5. 想再选第二层：等扫描（或直接在 `daily` 高亮时按选择）进入，`water`/`rest` 每 400ms 循环推进；在「我想休息」高亮时按选择即提交 `rest`。

更深的路径也可直接走通：根层 `place` → `indoors` → `desk`（`door` 在 fixture 中静态 `enabled:false`，会被跳过，所以进入 `indoors` 后首个高亮是「去桌边」）。

### 动态 enabled 与暂停/恢复（页面下方面板）

「动态 enabled」列出整棵树（按层级缩进），每个节点有 **禁用/启用** 按钮，点击同样经 `sendEvent` 发出 `enable {id, enabled}`：

- 禁用**当前高亮项**：状态机从原位置（含该位置）向后循环寻找下一个可用项，原因日志给出 `cursor-relocated`（例如扫描到 `rest` 后禁用它，会立刻回迁到 `water`）；被禁用的高亮项不可能被提交。
- 把当前组的可用项**全部禁用**（例如在 `daily` 内依次禁用 `water`、`rest`）：页面出现橙色等待横幅、状态点变灰、列表无高亮，状态机 `waiting=true` 并停止推进；此后的 `tick` 只走时钟、不产生步进一步，等待中的选择不会提交。
- 重新启用任意一个项：立即 `group-resumed`，从**首个可用项**重新开始并重置扫描相位；停用期间的边界与提交**不补发**。
- 禁用一个**分组自身**会屏蔽其全部后代（例如在根层禁用 `daily`，根层高亮会从 `daily` 后移到 `reply`，且 `water/rest` 均变为不可用）。
- 「重置会话」清空当前位置与历史并回到初始状态（会二次确认）。

### 刷新继续

会话 id 保存在 `localStorage`，同时服务端用 cookie 兜底。刷新页面时 `GET /api/state` 取回完整状态：面包屑、高亮项、按住状态、逻辑时钟、提交历史全部恢复；页面把客户端逻辑时钟锚定到 `state.clock` 后继续产生 `tick`，因此刷新后扫描从同一逻辑位置续走。若刷新发生在开关按住期间，页面会补发 `release` 清理 `held`。

## 三、状态机契约（`src/core.mjs`）

```js
import { createScanner, dispatch, getView } from './src/core.mjs';
const state = createScanner(config);                 // config = fixtures/scanner.json 的 config
const result = dispatch(state, event);               // { state, committed, announcements }
// 出错时：{ state(=入参原引用), committed: [], announcements: [], error: { code, message, ... } }
```

- `createScanner(config)` 返回初始状态（纯数据、可 JSON 持久化；内部把树归一化为 `nodes` 索引，不保留对 `config` 的引用）。
- `dispatch` 是**纯函数**：不修改传入的 `state` / `config`（校验通过后内部 `structuredClone`）；错误事件原样返回输入状态。
- `event` 字段：
  - `{ type:'tick', at }`
  - `{ type:'press'|'release', switch:'select'|'back', at }`
  - `{ type:'enable', id, enabled:boolean, at }`
  - `{ type:'undo', at }`
  - `at` 为非负有限毫秒（逻辑时钟）。
- 返回值中的 `committed` 只包含**本次调用新提交**的叶子，元素严格为 `{ id, text }`（固定消费者用 `assert.deepEqual` 精确比对）；全部历史在 `state.history`（条目另含 `seq/at`）。`announcements` 为 `{ code, message, ... }` 数组，`message` 是可直接展示的中文原因。
- `getView(state, now?)` 返回页面投影：面包屑路径、当前层 items（含 `highlighted/effectiveEnabled/available`）、`cursor`、`waiting`、`scanProgress`、`output`（历史文本拼接）、`history`、全树节点状态等。

### 时钟与扫描语义（题目硬性约定）

1. 逻辑时钟初始为 `0`。每个**有效事件**先把时钟推进到 `at`：推进过程中按 `scanMs` 处理所有到期扫描边界（**恰好在 `at` 的边界也算**，一次边界只推进一步到下一个可用项并循环），然后才处理事件。
2. `tick` 只触发时钟推进，事件处理本身**不额外多走一步**；同一 `at` 的重复 `tick` 不会重复步进。
3. 过期判定是 `at < state.clock`；`at === lastAt` 不过期，同一时刻的事件按**输入顺序**处理（测试覆盖了 `tick→press` 与 `enable→press` / `press→enable` 同刻不同序的不同结果）。过期事件返回 `STALE_EVENT`，服务端回 `409` 且不落库。
4. 进入任意组（含初始根层）时高亮**首个可用项**，并把下一边界设为 `进入时刻 + scanMs`；返回父组恢复刚才进入的分组位置（若该组此刻不可用，则从原位置向后找下一个可用项），恢复后给完整 dwell 间隔。
5. 叶子提交**不移动高亮、不重置相位**——移动只由时钟边界驱动；“只提交一次”由按下边沿门控保证，再次提交需要新的按下边沿（以及去抖间隔）。

### 开关边沿与去抖

- 每个开关独立维护 `held` 与 `lastAcceptedAt`。
- `press` 被接受需要同时满足：① 当前未按住（新边沿；按住期间的重复 press / 键盘自动重复一律 `hold-repeat-blocked`，不动作、不更新计时）；② 距该开关**上次被接受的 press** 的时间 `>= debounceMs`（否则 `debounce-blocked`）。首个 press 无历史，直接接受。
- 去抖计时从上次**被接受**的 press 起算；`release` 只把 `held` 置 false，**不重置** `lastAcceptedAt`。即使间隔已到，没有 release 也不能再次触发。被去抖拒绝的 press 仍会如实记录按住状态，随后的 release 解除。

### 可用性、禁用与恢复

- 节点有效可用 = 自身 `enabled`（缺省 true，`enable` 事件可覆盖）且所有祖先组 enabled；分组还要求至少一个可用后代。静态 `enabled:false`（如 `door`）与动态禁用走同一套判定。
- 动态 `enable` 后协调当前层：整层无可用 → `waiting` 并停止推进；从 waiting 恢复 → 首个可用项 + 重置相位；当前高亮变得不可用 → 从原位置（含）向后循环找下一个可用项。

### undo

- 只弹出 `state.history` 最近一条；`committed` 为空、不移动 `cursorId`、不改 `path`、不产生新选择；无历史时返回 `undo-empty` 公告。

## 四、HTTP API（`server.mjs`）

| 方法与路径 | 说明 |
| --- | --- |
| `GET /`、`/index.html`、`/app.js`、`/styles.css`、`/core.mjs`（`/src/core.mjs` 同义） | 静态页面与同一份状态机（固定白名单路由） |
| `GET /api/config` | 返回 `fixtures/scanner.json` 的 `config` |
| `GET /api/state` | 解析会话（`X-Session-Id` 头 / `?sid=` / `scanner_sid` cookie）；不存在则自动创建；返回 `{ sessionId, state, view }` |
| `POST /api/sessions` | 显式新建会话，返回 `{ sessionId, state, view }` 并种 cookie |
| `POST /api/session/reset` | 重置当前会话为全新初始状态 |
| `POST /api/events` | 请求体 `{ "event": { ... } }`（也接受直接事件对象）；按会话串行分发；成功返回 `{ ok, sessionId, state, view, committed, announcements }`；过期返回 `409 { ok:false, error:{code:'STALE_EVENT',...} }`，非法事件返回 `400`，且**都不写存储** |

`server.mjs` 同时导出 `createApp({ config, store })` / `SessionStore` / `loadFixtureConfig`，测试通过 `app.handler` 以 mock req/res 直接驱动（沙箱禁止监听端口时也能完整覆盖路由、序列化、会话与持久化语义）。

## 五、测试与验收

```sh
sh taskcheck.sh
```

`taskcheck.sh` 会：

1. 检查 `server.mjs` / `public/index.html` / `src/core.mjs` / `test/task.test.mjs` 存在；
2. 运行固定消费者 `node contract-consumer.mjs`（验证最小 API 行为与 fixture 结构）；
3. 运行 `node --test test/task.test.mjs` 并校验 TAP 汇总 `# pass N`（N≥1）、`# fail 0`、`# skipped 0`。

[`test/task.test.mjs`](test/task.test.mjs) 共 20 个用例，真实覆盖题目要求的每一个场景：

- 纯函数不可变性、`createScanner` 独立性、固定消费者精确契约；
- 嵌套进入 / 逐层返回 / 分组位置恢复 / 根层返回不清历史 / 再进入从首个开始；
- fixture 三层嵌套 `root→place→indoors→desk` 与静态禁用 `door` 跳过；
- 同刻 `tick` 与 `press`（边界先处理、tick 不多走、同刻事件按输入顺序的两种相反结果）；
- 按住不连发、去抖从上次接受 press 计时、release 不重置、无 release 不触发（select 与 back 两个开关）；
- 禁用当前项后从原位置向后找可用项、禁用组屏蔽后代；
- 整组暂停 / tick 不推进 / 等待中选择无效 / 恢复从首个开始且不补发；
- undo 保留位置、空撤销、撤销后再选择；
- 过期 `STALE_EVENT` 不改会话、同 at 不过期、各类非法事件；
- fixture 自带 7 事件完整轨迹；
- 服务端处理器：建会话/静态资源、刷新恢复续扫、409 过期不落库、文件存储跨实例恢复、undo/reset。

已在 Node `v22.23.5` 与 `v26.13.1` 下分别运行 `sh taskcheck.sh`，均退出码 0（20 pass / 0 fail / 0 skipped；固定消费者输出 `case_9595255c_CONSUMER_OK`）。此外用最小 DOM 桩加载真实 `public/app.js` 对接真实服务处理器，跑通了鼠标/键盘/ enable 面板/ undo 的完整页面流程。

## 六、文件清单

```
server.mjs               Node HTTP 服务：静态托管 + 会话 + 事件 API + 文件持久化
src/core.mjs             纯状态机：createScanner / dispatch / getView（浏览器与服务端共用）
public/index.html        页面结构（层级、扫描列表、输出、历史、双开关、原因日志、enable 面板）
public/app.js            浏览器客户端：唯一事件入口 sendEvent、会话恢复、tick、渲染与输入绑定
public/styles.css        原生 CSS（大触控目标、高亮/禁用/等待样式、响应式与 reduced-motion）
test/task.test.mjs       node:test 任务测试（20 用例）
fixtures/scanner.json    输入样例（树 + config + 7 个示例事件）
contract-consumer.mjs    题目固定消费者（taskcheck 运行）
fixture-check.mjs        样例结构检查
taskcheck.sh             题目验收脚本
package.json             ESM 声明与脚本
README.md                本操作说明
```
