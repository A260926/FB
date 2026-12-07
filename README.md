Node 26；`node task_support/run.mjs baseline` 运行真实Nunjucks编译器、Frame、继承、super、异步loader和filter路径。install.cjs只将vendor内固定asap 2.0.6及a-sync-waterfall 1.0.1本地复制到node_modules，无网络、npm或脚本安装。目录保留上游生产nunjucks源码及BSD-2-Clause许可证。watch模式未启用，不依赖可选chokidar；不运行上游发布CLI，不需要commander。

`node task_support/run.mjs target` 执行基线及新增test/include-scope.mjs、demo/scopes.mjs。两者导出非空cases数组，每项是{name, async run(a)}，a为计数包装的Node assert/strict。测试必须包含snapshot、overrides、inheritance、concurrency、errors、compatibility，示例也实际断言结果。缺文件、空cases、缺组、重复名称、无断言、异常都失败。

task_support/harness.cjs提供真实Loader子类ControlledLoader(sources, heldNames)，sources为模板名到正文的映射。被held的getSource保存在pending，release(name,error?)显式放行最早同名请求；相对路径按POSIX模板名解析。gates()提供真实异步filter的filter、pending和release(value,error?)；render/renderString只是回调转Promise，不修改作用域、缓存或编译器。可直接使用上游FileSystemLoader、Environment、Template、compiler和PrecompiledLoader补充测试。
