需要 Node.js 22.12+ 和 tar。install.sh 仅解压随包 vendor/node-deps.tar.gz 到 .task-deps，不访问网络。
bash task_support/run.sh baseline 构建 src 并执行现有生产入口。
bash task_support/run.sh target 需要新增 sources-target.mjs，默认导出 async ({scenario,check})=>...，逐一 await scenario(name,async()=>{check(condition,'explanation');...})。
必需组名：merge、orphan、interaction、lifecycle、compatibility，每组至少三个运行时断言。空跑、漏组、提前退出、失败断言均失败。
构建提供 CJS 与 browser ESM；浏览器示例可 import ../.task-build/esm/index.js，并先执行安装与构建，通过静态文件服务器打开。
DOM帮助在 dom.mjs，使用 jsdom 且没有布局引擎；可核对原生option、FormData、组件事件和搜索结果，真实布局与键盘仍需浏览器示例。

## 多来源目录

`bash task_support/run.sh target` 会构建当前 `src` 并执行 `sources-target.mjs`，覆盖 merge、orphan、interaction、lifecycle、compatibility 五组断言。

浏览器示例 `task_support/sources-demo.html` 从 `../.task-build/esm/index.js` 引入组件。先在仓库根目录执行 `bash task_support/run.sh baseline`（或 target）完成安装与构建，再用静态文件服务器打开该页面（例如 `python3 -m http.server 8000` 后访问 `http://localhost:8000/task_support/sources-demo.html`）。示例提供三个可增删的来源、合并搜索输入框，以及用真实 `FormData` 显示提交值。
