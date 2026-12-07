# DeskDocs windows · 固定宿主协调器

Node.js 22+，零 npm 依赖（仅 Node 内置模块与 `vendor/sysend.js`）。
旧行为是每个窗口经 `app/transport.mjs` 广播 `deskdoc://` 链接后，同工作区所有窗口都装载并抢焦点；
现在新增固定宿主 `app/dispatcher.mjs`（`createDispatcher({bus})`）统一调度，接收窗口继续使用 `app/window.mjs` 的 `createWindow`。
sysend 已提供广播、窗口 id 与跨上下文消息，本应用只在其上定义定向信封（`to/from`），不引入选主库。

## 角色页面怎么打开

先启动静态服务（仓库根目录）：

```bash
node support/serve.mjs
# http://127.0.0.1:8080
```

1. **先开宿主协调器页面**（这一轮期间始终保持打开）：
   <http://127.0.0.1:8080/examples/host.html>
   宿主页可直接提交链接、取消请求，并实时显示「已登记窗口」表（id/workspace/focused/当前文档/忙碌）、
   `snapshot().requests` 表（requestId/status/owner/attempt）和事件日志；页上按钮可一键打开下面的窗口。
2. **再开多个接收窗口**（也可以直接点窗口页顶部的角色链接）：
   - Alpha-1：<http://127.0.0.1:8080/?workspace=alpha&id=alpha-1>
   - Alpha-2：<http://127.0.0.1:8080/?workspace=alpha&id=alpha-2>
   - Beta-1：<http://127.0.0.1:8080/?workspace=beta&id=beta-1>
   - 慢速 Alpha（装载延迟 2.5s，用于取消/关窗演示）：<http://127.0.0.1:8080/?workspace=alpha&id=alpha-slow&slow=1>

窗口页（`examples/index.html` + `examples/browser.mjs`）启动即自动登记
`{id, workspace, focused:false, current}`，并在收到宿主 `register-ack` 后让 `ready()` 完成；
登记每 200ms 重试直到确认，所以宿主稍晚打开也能自动补上。窗口会上报真实的 focus/blur，
也可用「切换聚焦标记」按钮手动设置 `setFocused(boolean)`；`setWorkspace(name)` 可在地址上加 `workspace=` 后由新页面体现，
核心 API 同样支持运行时切换（立即清旧视图、中止旧指派并重新登记）。

建议演示路径：

- **接收者优先级**：开 Host + Alpha-1 + Alpha-2 + Beta-1，在宿主页提交
  `deskdoc://open/alpha/intro?anchor=start`。无文档/聚焦优势时按 id 升序选中 `alpha-1`；
  点击某个窗口使其聚焦后再提交，聚焦窗口优先；把同一文档换 anchor 再提交给已打开它的窗口，
  会保留 `current` 对象与输入 DOM、只更新 anchor/requestId 并聚焦，不重跑 load/render。
- **排队**：只开宿主页（或所有同工作区窗口都在忙）时提交，请求行显示 `queued / owner=null / attempt=0`；
  打开一个 Alpha 窗口后立即按宿主收到顺序派发。
- **取消**：打开「慢速 Alpha」并让它成为接收者（例如只开它），提交后在宿主页请求行点「取消」
  （或调用同步的 `dispatcher.cancel(requestId)`）。`queued/loading` 时返回 `true` 并结算
  `{requestId,status:'canceled'}`，同时触发 `AbortSignal`；2.5s 后迟到的装载 Promise 即使忽略信号也不会渲染。
  宿主已发出 publish 允许后取消返回 `false`，仍等该次完成。
- **关窗转派**：让慢速 Alpha 接到请求后直接关闭该窗口（`beforeunload/pagehide` 发送 leave 并 `dispose()`），
  宿主释放该窗口并把请求 `attempt+1` 转派给其他 Alpha 窗口；若当时没有候选则排队等待新窗口登记。

浏览器内只走同源现代浏览器的 BroadcastChannel 路径（sysend 的 BC 通道；Node 适配见下），
不做跨设备、宿主崩溃恢复或不合作窗口。

## 核心协议与状态

- 窗口 → 宿主：`register` / `focus` / `submit` / `loaded`（load 完成、表示可发布）/ `load-failed` / `published`（发布确认）/ `leave`。
- 宿主 → 窗口：`register-ack` / `assign`（含 `attempt` 与一次性 `token`）/ `publish`（发布允许）/ `abort` / `result` / `result-error`。
- 选择规则：仅同 workspace 且无未结束任务的窗口；优先级 ① 已打开目标文档（文档复用）② focused ③ id 字符串升序；
  同优先级也按 id 升序。无候选或全忙则按宿主收到顺序排队。
- 两阶段发布：`load(doc,{signal})` 完成只发 `loaded`；宿主确认指派仍有效才回 `publish`；
  窗口随后更新 `current`（`{doc,anchor,requestId,title,text}`）、调用 `render(current)` 与 `focus({anchor})`，
  再回 `published`；宿主此刻才把结果定为 `{requestId,status:'opened',owner}`。
- 取消/卸载/切换/失败与迟到消息都带 `requestId+attempt+token` 校验：旧会话的 ready、publish、确认和迟到 Promise
  不能复活已取消或已重派的任务；失去指派即 `AbortController.abort()`。
- `cancel(requestId)` 为同步方法：仅 `queued/loading` 返回 `true`；进入 `publishing`（已发允许发布）后返回 `false`。
- load 失败：该请求不再选同一窗口（`failedWindows`），继续尝试其他候选；同工作区匹配窗口全部尝试失败才返回
  `{requestId,status:'failed'}`。正常卸载/切换后可等待新窗口。
- `dispatcher.snapshot().requests` 每项恰为 `{requestId,status,owner,null|id,attempt}`；每次转派 `attempt` 加一。
  `window.snapshot().current` 保留 `doc/anchor/requestId/title/text`（同一引用，复用路径就地更新）。
  `dispatcher.dispose()` 退订并拒绝所有未结束 Promise；窗口 `dispose()` 可重复调用，清监听、中止会话并清空旧视图。
- 重复 `requestId` + 相同解析链接合并为同一结果 Promise（两个入口都生效）；同 id 不同链接时新提交被拒绝，原请求不变。

## 测试与验证

- `tests/dispatch.test.mjs` 导出非空 `cases`，每项仅 `{name,run(check)}`，全部经固定
  `check.ok/equal/deepEqual/throws` 断言；必含 `recipientChoice`、`cancellationBoundary`、
  `windowHandoff`、`nativeTransport` 四组，覆盖优先级/文档复用、两入口重复、无窗口等待、忙窗口 FIFO、
  ready 前后取消、卸载重派、同 id 重新挂载、load 失败、迟到消息与 dispose。
  其中 `nativeTransport` 通过 `support/sysend-context.mjs` 加载**原始 vendor/sysend.js**，
  在 `node:worker_threads` 的隔离上下文里走真实原生 BroadcastChannel（`support/target-worker.mjs`），
  其余用例用 `support/memory-network.mjs` 的可控投递（可 `hold/release` 精确卡在 publish 边界）。
- 一键验收（先清空 `out/`，跑测试子进程计数断言，再跑固定生产消费者、真实 sysend worker 消费者与示例）：

```bash
node support/target.mjs
```

  期望输出 `TARGET dispatch tests, production consumer and example passed`，并生成
  `out/dispatch.json`（`firstOwner:"b"`、`obsoleteRenders:0`）与
  `out/window-demo.json`（`opened:1,canceled:1,lateRenders:0,owners` 非空）。
- 单独跑测试运行器：`node support/run-regressions.mjs tests/dispatch.test.mjs`。
- 确定性示例（真实协调器+窗口、内存可控投递，演示一个打开、一个取消、一次关窗转派）：
  `node examples/dispatch-demo.mjs` → `out/window-demo.json`。
- 真实 sysend + worker_threads 的跨窗口生产路径基线：`node support/baseline.mjs`
  （host worker + alpha/a2/b 窗口 worker，独立 JS 上下文与原生 BroadcastChannel）。
- Node 适配说明：`support/sysend-context.mjs` 仅补齐 sysend 所需浏览器全局，跟踪启动仍用上游逻辑；
  localStorage stub 不传播存储事件，因此 Node 侧验证走 BroadcastChannel 路径（与浏览器现代路径一致）。
