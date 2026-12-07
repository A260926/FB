# 运行入口
Node 原生模块与本机 Chrome，无 npm 安装。`node task_support/run.mjs baseline` 调用原有生产客户端；`node task_support/run.mjs target` 分别在开发、生产客户端下运行固定消费者、补充测试和示例。可用 CHROME 指定浏览器可执行路径。

新增 tests/scopes.target.js 导出 async ordering、ownership、hot，入参为 {api,check,until,Socket,host,runtime}。每组必须实际调用 check；异常即失败。用 check(boolean,message) 断言真实 DOM。测试每组自行清理 scope；style 永久节点使用不同 ID，不干扰其他组。hot 在 dev 下测试 style 更新及 Socket.current.handlers.message({data:JSON.stringify({type:'update',changes:[...]})})；prod 下验证 style 兼容更新与所有权。

新增 examples/scopes.html 可独立查看；examples/scopes.js 导出 mountDemo(host,api)，返回 {dispose}。示例提供 data-view="home"、data-view="detail" 的按钮和 data-sample 的样式目标。home 使用 base→theme，detail 使用 base→accent；相应 computed color 为 rgb(0, 0, 180) 和 rgb(0, 140, 0)。入口调用 mountDemo 并传入实际客户端 API，切换时用新增 scope。运行器还独立调用 mountDemo 点击按钮核对实际颜色。测试和示例不得修改 task_support 中的守卫或消费者。
