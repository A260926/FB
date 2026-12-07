Node 26 和 Chrome/Chromium。设置 CHROME_BIN 为浏览器可执行文件后运行 `node task_support/browser.mjs baseline`。

三个 packages 目录保留固定上游生产 TypeScript，build.mjs 使用 vendor/typescript 中固定的 TypeScript 5.9.3 编译器重新生成 .task-build 中的浏览器 ESM；无 npm 安装步骤。这里只使用不需要标准库声明文件的 transpileModule。task_support/api.mjs 重导出本次构建后的 API 和 VNodeFlags。

新增 test/documents.browser.mjs 和 demo/documents.mjs，各导出 async run(assert)，assert 提供 ok、equal、deepEqual。测试返回包含 documents、migration、reentrant、cleanup 的场景名数组；示例也要实际检查输出，另提供 demo/documents.html 可操作页面。`node task_support/browser.mjs target` 会拒绝缺失文件、缺失 run、无断言或缺少场景。浏览器页面可使用真实 iframe、DOM、MouseEvent 和 KeyboardEvent。不要调用 Node API；生成页在真实 Chromium 中运行。所有路径都相对源码根目录。
