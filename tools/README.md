运行环境：Node.js 20 或更新版本，以及系统 tar；不需要 npm 下载、账号或服务。

`node tools/install.mjs` 校验并展开随包依赖，`npm run build` 编译生产 src。`npm run baseline` 仅演示起始行为，不表示上下文导航已完成。

新增 `tests/context.test.mjs`，导出 `cases` 数组，每项为 `{name, async run(check) { ... }}`。五个 name 必须各出现一次：`frames`、`availability`、`reconcile`、`hotkeys`、`lifecycle`。分别验证逐层恢复、谓词与所有交互入口的一致性、替换数据/失效祖先的恢复、动作快捷键更新、解绑与重连的监听所有权。每组通过传入的 Node strict assert 兼容 `check` 实际执行至少一条断言，例如 `check.equal(actual, expected)`；错误和未处理的 Promise 拒绝都会失败，不支持 skip/todo。请不要只断言工具自身或常量。

DOM 环境可复用 `tools/dom.mjs` 的 window、settle、input、rows、selectedId、press，再动态导入 `dist/ninja-keys.js`。新元素在 append 前设置 `noAutoLoadMdIcons=true`，避免字体加载。使用真实自定义元素和 shadow DOM，不要替换生产组件、hotkeys 或渲染器。工具使用 JSDOM，不承担浏览器像素布局或屏幕阅读器验证；scrollIntoView 在该运行时为空操作。MWC 的 .css.js 模块由 material-loader.mjs 按其原有打包器规则解析，生产文件没有改写。用例结束后可调用 window.close() 清理定时任务。

`npm run build && node tools/verify.mjs` 编译后运行这些用例。runner 为每组记录实际断言次数并由父进程核对完成报告；文件缺失、空文件、空数组、无断言、skip/todo、提前退出和失败断言均返回非零。一个组可包含多段交互，必要时使用新组件隔离状态；用例应主动移除组件并清理 DOM。
