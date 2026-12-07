固定生产源码来自 github/hotkey，src、LICENSE、README.md 原样保留。原 README 的 npm/vitest 开发流程不属于这里的离线入口。

现有功能检查：`node support/dom-baseline.mjs`，Node >=20；happy-dom 20.0.11 与依赖、TypeScript 5.6.3 已固定随 vendor 提供，不执行 npm install。基线覆盖真实 DOM 实现上的键盘事件冒泡、输入保护、scope动作、sequence、取消和卸载；不声明它证明浏览器原生影子树重定向或焦点行为。

真实浏览器检查：`node support/run.mjs`，需要已安装的 Chrome/Chromium，可设置 CHROME_BIN；`node support/run.mjs --serve` 在 127.0.0.1:4173 提供包含开放影子根和slot的演示页。support/browser-case.js 为可扩展的浏览器用例入口，support/demo.js 只配置原有API，不实现新路由功能。
