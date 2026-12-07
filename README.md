# DeskDocs windows
Node.js 22+，无 npm 安装。`node support/baseline.mjs` 使用真正 worker_threads + 原始 sysend + 原生 BroadcastChannel 运行生产 app/window.mjs；每个 worker 有独立 JS 上下文，不共享应用内存。
`node support/serve.mjs` 打开 8080，页面可另开 alpha/beta 窗口并发送 deskdoc:// 链接。目前所有同工作区窗口均会加载，不存在 dispatcher，也没有重复请求裁决、取消或重派。
Node 适配仅提供 sysend 所需的浏览器全局，跟踪启动仍用上游逻辑；localStorage stub 不传播存储事件，基线仅验证 BroadcastChannel 路径。
完成扩展后 `node support/target.mjs` 要求新测试与演示文件，并运行固定消费者；out 每次先删除。

新增 tests/dispatch.test.mjs 导出 cases 数组，每项只含 name/run(check)，至少包含 recipientChoice、cancellationBoundary、windowHandoff、nativeTransport；每例必须经固定 check.ok/equal/deepEqual/throws 实际断言，零断言、吞错、skip/todo 或提前退出均失败。support/run-regressions.mjs 使用子进程IPC完成消息。
