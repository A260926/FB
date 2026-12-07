需要 Node.js 22.12+ 和 tar。install.sh 仅解压随包 vendor/node-deps.tar.gz 到 .task-deps，不访问网络。
bash task_support/run.sh baseline 构建 src 并执行现有生产入口。
bash task_support/run.sh target 需要新增 sources-target.mjs，默认导出 async ({scenario,check})=>...，逐一 await scenario(name,async()=>{check(condition,'explanation');...})。
必需组名：merge、orphan、interaction、lifecycle、compatibility，每组至少三个运行时断言。空跑、漏组、提前退出、失败断言均失败。
构建提供 CJS 与 browser ESM；浏览器示例可 import ../.task-build/esm/index.js，并先执行安装与构建，通过静态文件服务器打开。
DOM帮助在 dom.mjs，使用 jsdom 且没有布局引擎；可核对原生option、FormData、组件事件和搜索结果，真实布局与键盘仍需浏览器示例。
