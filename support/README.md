Node.js 22+。先运行 `node support/install.cjs`，它仅从 vendor/packages 复制固定依赖，不访问网络。然后运行 `node support/run.cjs baseline`。

新增 `test/negotiation-vary.test.cjs` 使用 node:test，声明四个顶层测试：dependency-recording、header-lifecycle、commit-barrier、request-isolation。每组实际发 HTTP 请求并断言返回和头，不能跳过测试。`node support/run.cjs target` 显式执行这个文件并检查四组均已运行。开发示例放 examples，启动方式写在示例旁。

lib 和根 package.json 来自固定 Koa 提交；vendor/install-map.json 记录每份依赖名称和版本，vendor/dependencies-lock.json 保留 registry 地址与 integrity。许可证随每份源码保留。目标功能尚未实现。
