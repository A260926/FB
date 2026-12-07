这是 Lexical 模型核心、官方 headless 和 history 的固定源码子集。上游说明见 UPSTREAM-README.md，许可证见 LICENSE。

使用 Node.js 20 或更新版本，执行 node --test support/baseline.test.cjs。固定 esbuild-wasm 已随 support/vendor 提供，无需安装包；构建输出写到操作系统临时目录并自动清理。此入口不创建 DOM，也不验证浏览器布局或焦点。

packages 中的生产源码保持上游原样。support/runtime.cjs 只负责从真实源码构建和装载；support/utils-entry.ts 重导出真实 mergeRegister。基线演示真实节点移动、文本点身份，以及官方历史插件的撤销重做。
