需要 Node.js 22.12+ 和 tar。install.sh 从随包 vendor/node-deps.tar.gz 解压到 .task-deps，不访问网络。
bash task_support/run.sh baseline 构建 src，再实际 create slider、setHandle、reset，并用鼠标事件拖动现有drag-all连接带。
bash task_support/run.sh target 需要新增 groups-target.mjs，默认导出 async ({scenario,check})=>...，逐一 await scenario(name,async()=>{check(condition,'explanation');...})。
必需组名：lattice、input、commit、reconfigure、compatibility，每组至少三个实际断言。空跑、漏组、无断言、提前退出均失败。
dom.mjs提供jsdom、矩形fixture和可控RAF。jsdom没有布局引擎；自动事件测试需要设置滑轨base矩形，真实浏览器的方向/触屏交互另在示例观察。
浏览器页面可import ../.task-build/esm/nouislider.js并引用../nouislider.css，先执行安装和构建，再用静态文件服务器打开。
