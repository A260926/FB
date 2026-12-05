使用 Node.js >=24。node support/baseline.mjs 执行真实 src/wrapper.js、autocomplete.js 和 Status 的单选对照及现状见证。
新测试从 ../support/dom.mjs 可导入 autocomplete、window、document、flush、closeDOM。flush 等待组件两个零延时更新周期；测试结束调用 await closeDOM() 清掉轮询和状态播报定时器。
node support/run-target.mjs 执行 test/multiple-select.test.mjs，使用 node:test 和 node:assert/strict；运行结果保留 support/results/target.log。
register.mjs 每次直接读取 JSX 生产源码，由随附 TypeScript 5.8.3 现场转换为 createElement 调用，不生成或复用旧编译产物。渲染用固定 Preact 8.5.3，DOM 为 jsdom 26.1.0，完整固定的传递运行依赖随附。许可证与发布来源保存在 vendor 中。不需要 npm install。
