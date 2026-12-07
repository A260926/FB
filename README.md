这是 Quill 核心及其模块的固定真实源码子集。许可证见 LICENSE，上游说明见 UPSTREAM-README.md。

使用 Node.js 20 或更新版本，执行 node --test support/baseline.test.cjs。所有依赖和许可证已在 support/tools 中提供，无需 npm install。support/runtime.cjs 用固定 esbuild-wasm 构建原始 TypeScript，并装载真实 jsdom；构建临时文件在退出时清理。

基线演示默认 uploader 读取两个本地 File、按顺序插图、撤销重做以及 MIME 过滤。基线不验证图像解码、浏览器滚动和拖放坐标；scrollSelectionIntoView 被关闭以排除布局滚动，编辑模型、DOM、FileReader 和 history 均是真实实现。
