# 离线运行

需要 Node.js 20 或更新版本；制作基线时使用 Node.js v26.0.0。无需 npm install。直接在本目录运行 `node support/run.mjs`，入口会加载 vendor 中固定的 jsdom 26.1.0 及实际组件源码。DOM 来自 jsdom，不提供浏览器布局或像素输出。

新增的组件测试写为 `support/subtree.test.js`，用 `node support/run.mjs support/subtree.test.js` 运行。脚本在已加载组件的 jsdom window 中执行，可用 `window.check(condition, label)` 断言、`window.observe(label, value)` 记录观测，异步完成后调用 `window.done()`；异常交给 `window.fail(error)`。所有测试都有 30 秒上限。默认的 support/baseline.js 只检查现存功能。

上游源码及许可保持原样，版本见 DEPENDENCIES.json 与 vendor/dom/package-lock.json。support 目录只提供构建、加载和观测入口。jQuery 及组件需要的 jQuery UI 子集直接来自同一上游 Git 快照。
