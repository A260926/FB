# 触摸任务编排板

Node.js >=22 + Chrome/Chromium。运行 `node tools/serve.mjs`，在浏览器打开终端打印的地址，切到触摸设备模式拖动卡片。默认使用单容器滚动；“滚动接力”按钮等待新工厂函数。

`node tools/run.mjs baseline` 在独立临时Chrome profile中回放固定的现有行为；`node tools/run.mjs target` 等待新增API、测试和示例后回放。浏览器路径可由CHROME_BIN指定，兼容Chrome for Testing的chrome-headless-shell；若Mach子进程注册受限，设置CHROME_SINGLE_PROCESS=1启用单进程兼容模式。运行不下载任何npm依赖或浏览器。浏览器必须由运行环境预先提供；在macOS进程注册受限环境中可使用CHROME_BIN选择headless-shell。

vendor/mobile-drag-drop.js和vendor/scroll-behaviour.js是上游release文件原件，可直接编辑，无编译步骤。vendor/default.css和vendor/LICENSE同源。app、fixtures、tools和docs为这个触摸应用创建的初始上下文与检查支架。src/保留同提交TypeScript原始参考及source map引用，实际运行与修改入口为vendor中的JavaScript，不依赖TypeScript编译。新功能尚未实现，target初始失败是正常状态，不能用baseline代替它。

上游来源 timruffles/mobile-drag-drop，MIT。业务示例与支架允许按MIT使用。浏览器为外部运行时，许可证以各发行版为准。
