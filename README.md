# 跨页面工具菜单

用 Chrome 打开 index.html，打开菜单后可继续打开子菜单，通过按钮关闭。应用以真实 Preact Portal 渲染到共享容器。app/store.mjs 维护正常开关状态，view.mjs 构建生产视图，workbench.mjs 渲染和销毁。外部手势关闭尚未实现。

`node tools/baseline.mjs` 检查现有生产状态、VNode生成与Portal目标引用，不声称真实DOM或指针验证。`node tools/check.mjs baseline` 在独立 Chrome 中检查实际Portal与按钮。新能力契约见 docs/boundary-contract.md；完成后执行 `node tools/check.mjs target`，结果写入 out/target.json。新增 tests 和 examples 必须实际运行，缺失或空文件会报错。

无 npm 安装。Node >=22 需原生 WebSocket；Chrome 默认 /Applications/Google Chrome.app/Contents/MacOS/Google Chrome，也可用 CHROME_BIN 指定。公开运行库及MIT许可证位于vendor，来源与唯一的相对import兼容修改见SOURCES.md。
