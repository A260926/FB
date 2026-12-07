# 审阅文稿工作台
需要 Node.js 22 或更新版本，构建入口使用随附同提交的npm编译发行件。所有运行依赖已固定在 node_modules 并保留许可证，无需安装npm依赖。

运行 `node tools/build.mjs && node tools/baseline.mjs`：对真实 Transform 做拆分、合并、wrap/lift、mirror映射及失败步骤断言，实际调用生产控制器与HTML渲染。`node examples/current.mjs` 生成现有静态批注页面 output/current.html，使用浏览器打开即可查看；现有控制器没有动态批注映射。

待开发API和返回值约定见 docs/anchors.md。实现后运行 `node tools/verify.mjs`；它重建上游核心，执行新增 cases/check 回归、独立消费者与回放例程，核对新生成的JSON/HTML。该页面是可查看的操作状态报告，不涉及焦点、selection、contenteditable或IME；作者未声称真实浏览器编辑交互已通过。

upstream/src原样来自固定提交，build是从同提交npm发行包复制的编译结果，不改变生产逻辑。依赖prosemirror-model及orderedmap是固定npm发行包；app、fixtures、tools、docs和当前例程是新建的正常初始应用上下文，未实现请求的批注锚点功能。

`node tools/build.mjs && node tools/serve.mjs` 提供真实可打开的结构编辑页面，按钮通过同一生产controller应用split或输入的Step JSON并重绘文稿和侧栏。初始undo/redo不可用，待新store接入后由控制器提供。作者基线验证状态层和HTML生成，未验证浏览器点击。

新增 `test/anchors.test.mjs` 导出 `cases`，每项为 `{name,run(check)}`；使用固定运行器提供的断言，接口和失败规则见 docs/anchors.md。可单独运行 `node tools/run-regressions.mjs test/anchors.test.mjs`。运行器逐例核对真实断言调用及子进程完成信号，不采信测试打印的 TAP 或自报计数。
