# Accessible Autocomplete 源码工作区

保留固定上游的 src/ 与 MIT 许可证。Node 22+（原生 WebSocket）及本机 Chrome/Chromium 是运行前提；可用 CHROME_BIN 指定浏览器。

`node task_support/browser.mjs --baseline` 在真实浏览器执行现有输入、键盘、select、FormData、异步 callback 和 Status 路径。
`node task_support/browser.mjs --serve` 打开手动页面；源码由随附 Sucrase 转换 JSX，Preact 8.5.3 是真实渲染运行时。先运行 `node task_support/install.mjs` 做本地复制，无需 npm install。
`node task_support/browser.mjs` 还会执行要求新增的 tests/streaming-select.test.js，模块必须导出 async run(check)，并实际调用 check；缺文件会失败。

vendor/ORIGINS.json 记录固定 npm 源与 integrity；仅保留编译 API 所需闭包及 Preact ESM，未保留 Webpack、Karma、WebDriver、DOM 模拟器或浏览器二进制。网络取源不属于运行命令。
