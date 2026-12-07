# 品牌素材上传服务

Node.js 20+，固定依赖已随初始源码提供，不运行 npm install。
`node app/server.cjs` 后打开 http://127.0.0.1:8080，可提交普通多文件表单。
生产路由 `app/upload.cjs` 通过真实 multiparty.Form 接收并返回 fields、files、skipped；文件元数据沿用上游形状，文件保留到服务结束供业务接走。
`node task_support/run.cjs baseline` 发真实 HTTP 请求，检查字段、三个落盘文件及逐字节内容。

需新增的场景文件 `test/admission.cjs` 导出 prefix、flow、failure、http 四个 async 函数，每个接收 t（check/equal/deepEqual）；禁止用跳过代替断言。测试直接 require `../index.js` 或生产路由，不复制解析器。
需新增例程 `examples/admission.cjs` 以 `node examples/admission.cjs URL OUTPUT` 运行，调用 URL 上传 fixtures/request.cjs 的 parts，将 task_support/http.cjs 的 post 返回对象 JSON 写到 OUTPUT；失败时退出非零。不要自行创建第二个服务器。
`node task_support/run.cjs target` 会运行基线、新场景、固定路由消费者及例程，并在每次例程前删除 `.output/admission.json`。

index.js 与 LICENSE 原样来自 multiparty。app、fixtures、task_support 和 baseline 是本地服务上下文与运行支架，不是上游源码。新功能尚未实现。
