# Session 源码工作区

生产 index.js、session/ 和 LICENSE 来自固定的 expressjs/session MIT 上游，未修改。运行需 Node.js 20+；不需要 Express、在线服务或账号。

先运行 `node task_support/install.cjs`，只从 vendor 本地复制固定依赖。官方 npm 分发版本、integrity 和许可证在 vendor/ORIGINS.json 及各包中；没有安装 devDependencies。

`node task_support/run.cjs --baseline` 启动回环临时 HTTP server，真实请求经 session 中间件、签名Cookie、MemoryStore 及 ServerResponse。并行先后用显式 gate，不靠 sleep。
`node demo/replay.cjs` 展示当前会话读写、延迟 save 和 logout。
`node task_support/run.cjs` 还执行要求新增的 tests/renewal.test.cjs；它必须导出 async function run({check,assert,createFixture,responseCookie,method,deferred}) 并实际调用 check。缺文件/空断言会失败，目标能力尚待实现。

http-fixture.cjs 的 options 原样传给真实中间件；可共享MemoryStore创建两个fixture。它只是HTTP消费者与调度控制，不实现SID别名或续换。原README保留供生产API参考。
