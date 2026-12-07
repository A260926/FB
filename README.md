# 视图样式运行时
src/client.js 与 src/client-prod.js 是 WMR 浏览器客户端的完整源文件，LICENSE 保留原文。app/ 是使用其 style API 的小型页面消费者，fixtures/ 是可见的正常 CSS。这里运行浏览器生产调用链，不包含开发打包服务器及其第三方构建链。

控制流基线运行 `node --experimental-vm-modules task_support/baseline.mjs`，它用局部DOM替身检查节点与href，不验证真实浏览器交互。可选真实页面基线为 `node task_support/run.mjs baseline`。浏览器查看 app/index.html 时需从项目根目录提供 HTTP 静态服务。新增能力的契约见任务说明和 task_support/README.md。
