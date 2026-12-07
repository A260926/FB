# 部署进度事件流

Node.js 20+，无 npm 依赖。`node app/server.cjs` 后访问 http://127.0.0.1:8081 查看普通进度事件。
`app/live-feed.mjs` 是页面的生产消费者，`createLiveFeed({url,render,EventSource,options})` 返回 `{source,destroy}`。新功能要求扩展 eventTarget/navigator 和生命周期，当前尚未实现。
`src/eventsource.js` 原样来自 Yaffle/EventSource，MIT；app、fixtures、test/baseline.cjs、task_support 是本地应用上下文与支架。

`node task_support/run.cjs baseline` 用手动时钟和可控Transport驱动真实生产解析器及控制器，断言分块CRLF事件、1000ms重连、游标与headers/credentials延续和销毁；再经Node FetchTransport访问真实HTTP页面/三份脚本并收到生产SSE事件。
`node task_support/browser.cjs` 使用系统Google Chrome真实渲染生产页面，只检查普通SSE事件显示，不证明BFCache真实往返。

新增 `test/lifecycle.cjs` 导出 reasons/retry/reentrant/page 四个 async 函数，每个接受t（check/equal/deepEqual）；fixtures/runtime.cjs可直接使用。Transport.onOpen可配置同步回调，wire.finishOnAbort可配置同步取消回调，clock.advance推进手动时间。禁止跳过测试代替断言。
新增 `examples/lifecycle.cjs`，以 `node examples/lifecycle.cjs OUTPUT` 运行。构造真实createLiveFeed与fixtures/runtime.cjs：打开/events并分发`id: 1\ndata: first\n\n`，pagehide后offline，再pageshow但保持离线，再online恢复，打开新连接分发`id: 2\ndata: second\n\n`，最后destroy。写入JSON `{messages:[{id:'1',text:'first'},{id:'2',text:'second'}],urls:['/events','/events?lastEventId=1']}`，内容必须取自实际render与connections；不能直接写常量结果。
`node task_support/run.cjs target` 运行基线、新场景、固定生产消费者和例程，先删除`.output/lifecycle.json`再检查新输出。
