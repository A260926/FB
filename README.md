# 分镜编辑器

使用 Node.js 22+ 与 Chrome，无需 npm 安装。`node tools/browser.mjs tests/baseline.html baseline` 运行真实浏览器正常路径；`node tools/serve.mjs` 提供 http://127.0.0.1:8080/index.html。设置 CHROME 可选择其他兼容浏览器可执行文件；受限 macOS 下可用官方 headless-shell 与 CHROME_SINGLE_PROCESS=1。

现有组件每次 perform 都生成历史，Editor.moveScene 会做场景移动再修改选择；它没有跨组件事务。上游 groupId 分组是已存在功能，vendor/undomanager.js 未改。CommandPolicy.rejectNext(label,direction) 为页面上的拒绝操作控制提供确定性输入，check 在每个命令修改前执行，拒绝只消费规则、不改变组件。当前标签有 scene.move、scene.remove、selection.set、shot.retarget:q1 等，direction 为 redo/undo。

未来 tests/transactions.browser.js 导出 async run(check, app)，使用 await check.test(name,fn) 和 check.ok/check.equal，至少一例、两个新断言，禁止 skip。examples/transaction-replay.js 导出 async run(app)，返回非空事件数组。`node tools/check-transactions.mjs` 消费实际编辑器、固定场景、新测试和回放。缺实现/测试/示例或空文件会失败。

Editor.snapshot 包含 scenes/shots/selected/index/undo/redo；history 保留 getIndex/getCommands/hasUndo/hasRedo 查询。transact 使用同步回调，返回 Promise 应在提交前拒绝并补偿已经执行的组件操作；所有同步回调的返回值（包括嵌套结果）照常透传。订阅者默认不抛错；通知中的重入操作必须在任何变更前拒绝。空事务不产生历史或通知；直接调用组件操作时作为一个隐式事务处理。成功的新编辑截断旧redo，失败不能截断。每个redo/undo命令只能保证它自己抛错前未修改组件，补偿方向不再拒绝。

上游MIT许可证见vendor/UNDO-LICENSE.md。其余是本地合成的多组件应用与检查支架，不是上游原项目文件。
