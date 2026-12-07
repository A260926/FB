运行需要 Node.js 和本地 Chrome/Chromium，不安装 npm 包。浏览器不随源码提供；可设置 CHROME_BIN 为可执行文件路径，未设置时检查常见安装位置及 PATH。

`node task_support/run-browser.cjs baseline` 使用真实浏览器验证既有 Mousetrap core 和 pause 插件。`demo/index.html` 可直接在浏览器打开，点击启用按钮，再把焦点放到工具按钮键入 g、x。

目标入口为 `node task_support/run-browser.cjs target`，要求新增 regression/scoped-sequences.js，在 window.scopeChecks 上提供 arbitration、focusPruning、lifecycle 函数。每组接收 check(condition,message)，必须有实际断言；缺文件或缺函数会失败。如增加生产插件，要将同一插件接入 task_support/browser.html 和 demo/index.html。

上游 core 和 pause 插件来自 ccampbell/mousetrap，完整许可证见 LICENSE；没有第三方 JavaScript 运行依赖。
