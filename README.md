# 跨页面工具菜单

用 Chrome 打开 index.html，打开菜单后可继续打开子菜单，通过按钮关闭。应用以真实 Preact Portal 渲染到共享容器。app/store.mjs 维护正常开关状态，view.mjs 构建生产视图，workbench.mjs 渲染和销毁。外部手势关闭由 app/boundaries.mjs 的 createBoundaryManager 提供：按下与抬起都按 elementFromPoint 的实际命中判断，只有两端都位于某层及其逻辑后代之外才关闭该层，一笔手势最多回调一次，接口契约见 docs/boundary-contract.md。

`node tools/baseline.mjs` 检查现有生产状态、VNode生成与Portal目标引用，不声称真实DOM或指针验证。`node tools/check.mjs baseline` 在独立 Chrome 中检查实际Portal与按钮。`node tools/check.mjs target` 运行 tools/consumer.mjs 的生产消费检查与 tests/boundaries.test.mjs 的 ownership、gestures、lifecycle 三组真实浏览器输入场景，结果写入 out/target.json。examples/boundaries.mjs 是可操作的嵌套菜单演示，展示关闭记录。新增 tests 和示例必须实际运行，缺失或空文件会报错。

无 npm 安装。Node >=22 需原生 WebSocket；Chrome 默认 /Applications/Google Chrome.app/Contents/MacOS/Google Chrome，也可用 CHROME_BIN 指定。公开运行库及MIT许可证位于vendor，来源与唯一的相对import兼容修改见SOURCES.md。
