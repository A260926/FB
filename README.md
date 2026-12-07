文稿审阅台的正常版本提供富文本编辑、作者选择、基稿预览和只读双坐标差异列表。

运行 `node task_support/run.mjs baseline` 检查生产 ReviewStore 和固定 ChangeSet；`node task_support/run.mjs browser-baseline` 单独检查真实 Chrome 编辑页面。两者结果分别记录，不能用状态层通过推断浏览器交互通过。
运行 `node app/server.mjs` 后访问输出的网址，文稿初值来自 fixtures/document.json。

运行环境：Node.js >=22（需要内置 WebSocket）、系统 Chrome。可通过 CHROME_BIN 指定兼容 Chromium 可执行文件。所有 JavaScript 依赖已固定并放在 vendor，运行不使用 npm install。浏览器回放每次创建独立临时用户目录，退出后删除；不使用个人浏览器配置。

上游 TypeScript 源码和测试分别放在 upstream-src、upstream-test，供对照；运行加载 vendor 中对应 npm 分发的 ESM。app/、tests/、task_support/、fixtures/ 和 public/ 是该应用的独立上下文，不是上游已有功能。vendor 只将 ESM 的依赖导入改成相对路径，包的许可证和其他文件保留原样。固定来源清单见 vendor/PROVENANCE.json。

目标入口为 `node task_support/run.mjs target`。它要求新建 tests/review.test.mjs、tests/browser-review.mjs、examples/review.mjs，并真实调用扩展后的 ReviewStore；初始输入尚不提供这些新功能和文件。新增 node:test 用例调用 check(group, condition, message) 记录断言组，每组至少一条成功断言，不能跳过用例。withPage 的 page.evaluate(fn,arg) 在真实页面执行函数，page.send(method,params) 可调用 Chrome DevTools Protocol，例如 Input.insertText。桌面实例在 window.desk，可读取 store/view/render。运行产物仅生成在 reports/。

浏览器新用例文件导出 `cases` 非空数组，各项为 `{name, run: async ({page, check}) => {…}}`；name 非空且唯一，不支持 skip/todo。固定 browser-test-driver 以 node:test 执行各项，每项都调用真实 withPage，并要求传入的 `check(condition, message)` 至少成功一次。page 的接口与上述 withPage 相同。只有注释、空数组、空回调或跳过用例均失败。状态层新测试继续使用 `check(group, condition, message)`。

示例导出 `runExample({createStore})`，通过 `createStore(doc)` 创建一个 ReviewStore，调用该实例的 apply/decide 并返回它。先接受位置1的纯插入，再拒绝后方纯删除，恢复到双稿相同；随后继续 apply，留下一个待处理条目。固定消费者观察这个实例的真实方法调用和文档结果，只有控制台文字不能通过。示例直接作为脚本运行时，也应调用此流程并打印 `accepted=1 rejected=1 pending=1`；直接运行可自行提供 `doc => new ReviewStore(doc)` 工厂。
