# 部署进度事件流

Node.js 20+，无 npm 依赖。`node app/server.cjs` 后访问 http://127.0.0.1:8081 查看普通进度事件。
`app/live-feed.mjs` 是页面的生产消费者，`createLiveFeed({url,render,EventSource,options,eventTarget,navigator})` 返回 `{source,destroy}`。
`src/eventsource.js` 原样来自 Yaffle/EventSource，MIT，本地为其增加了 suspend/resume 生命周期；app、fixtures、test/baseline.cjs、task_support 是本地应用上下文与支架。

## EventSourcePolyfill 挂起/恢复

`source.suspend(reason='manual')` / `source.resume(reason='manual')` 用于往返缓存（BFCache）或网络离线时释放事件流连接，回来后继续显示后续进度。恢复沿用同一实例的监听器、headers、withCredentials 与 lastEventIdQueryParameterName，不需要 close 后重新 new。

- 挂起原因是非空字符串；非法原因（非字符串或空串）抛 `TypeError`。同一原因重复挂起只记一次；恢复一个不存在的原因没有副作用；只有所有原因都释放后才会恢复。
- 构造选项 `suspendReasons` 接受非空字符串数组，重复项合并；非法配置在创建传输或定时器前抛 `TypeError`。有初始原因时不打开连接、不安排定时器，`readyState` 保持 CONNECTING。
- 挂起时 `readyState` 为 CONNECTING，立即撤销当前物理连接与心跳、重试计时，不派发 open/message/error。`close()` 仍是永久 CLOSED，之后任何 resume 都不能复活。
- 最后一个原因释放时：挂起前是 OPEN 或正在建连，立即尝试一次新连接；正在等待失败重连，则只等待尚未用完的延迟（例如 1000ms 已等 400ms，挂起多久都不消耗剩余 600ms，恢复后再过 600ms 才打开一次）。挂起自身不增加失败退避级别。
- 新连接继续使用最近已经完整分发的事件 ID；未遇到事件结束空行的 data/id 被丢弃，不会拼接进新流。挂起后旧传输的 start/progress/finish 回调全部失效，取消过程中同步触发的 finish 不会安排重试。用户 message 回调里 suspend/resume/close 时，同一文本块的后续事件不会穿越这次连接切换。
- 无挂起操作的旧用法保持现有解析、游标和自动重连行为。

## 页面生命周期

`createLiveFeed` 新增可传入的 `eventTarget`（默认 `window`）和 `navigator`（默认浏览器 `navigator`）。pagehide 取得独立的 `page` 原因，pageshow 只释放 `page`；offline 取得 `offline` 原因，online 只释放 `offline`。启动时 `navigator.onLine===false` 通过构造选项 `suspendReasons` 直接以 offline 原因挂起，不先发请求；调用方已有的 `suspendReasons` 仍保留。网络恢复不会唤醒仍在 pagehide 中的页面，反之亦然；普通 visibilitychange 不当作离线。`destroy()` 解除四种页面事件监听与消息监听并 `close()`，重复调用和之后派发的页面事件都没有副作用，渲染回调不再执行。

`node task_support/run.cjs baseline` 用手动时钟和可控Transport驱动真实生产解析器及控制器，断言分块CRLF事件、1000ms重连、游标与headers/credentials延续和销毁；再经Node FetchTransport访问真实HTTP页面/三份脚本并收到生产SSE事件。
`node task_support/browser.cjs` 使用系统Google Chrome真实渲染生产页面，只检查普通SSE事件显示，不证明BFCache真实往返。

新增 `test/lifecycle.cjs` 导出 reasons/retry/reentrant/page 四个 async 函数，每个接受t（check/equal/deepEqual）；fixtures/runtime.cjs可直接使用。Transport.onOpen可配置同步回调，wire.finishOnAbort可配置同步取消回调，clock.advance推进手动时间。禁止跳过测试代替断言。
新增 `examples/lifecycle.cjs`，以 `node examples/lifecycle.cjs OUTPUT` 运行。构造真实createLiveFeed与fixtures/runtime.cjs：打开/events并分发`id: 1\ndata: first\n\n`，pagehide后offline，再pageshow但保持离线，再online恢复，打开新连接分发`id: 2\ndata: second\n\n`，最后destroy。写入JSON `{messages:[{id:'1',text:'first'},{id:'2',text:'second'}],urls:['/events','/events?lastEventId=1']}`，内容必须取自实际render与connections；不能直接写常量结果。
`node task_support/run.cjs target` 运行基线、新场景、固定生产消费者和例程，先删除`.output/lifecycle.json`再检查新输出。
