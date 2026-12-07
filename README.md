# 品牌素材上传服务

Node.js 20+，固定依赖已随初始源码提供，不运行 npm install。
`node app/server.cjs` 后打开 http://127.0.0.1:8080，可提交普通多文件表单。
生产路由 `app/upload.cjs` 通过真实 multiparty.Form 接收并返回 fields、files、skipped；文件元数据沿用上游形状，文件保留到服务结束供业务接走。
`node task_support/run.cjs baseline` 发真实 HTTP 请求，检查字段、三个落盘文件及逐字节内容。

需新增的场景文件 `test/admission.cjs` 导出 prefix、flow、failure、http 四个 async 函数，每个接收 t（check/equal/deepEqual）；禁止用跳过代替断言。测试直接 require `../index.js` 或生产路由，不复制解析器。
需新增例程 `examples/admission.cjs` 以 `node examples/admission.cjs URL OUTPUT` 运行，调用 URL 上传 fixtures/request.cjs 的 parts，将 task_support/http.cjs 的 post 返回对象 JSON 写到 OUTPUT；失败时退出非零。不要自行创建第二个服务器。
`node task_support/run.cjs target` 会运行基线、新场景、固定路由消费者及例程，并在每次例程前删除 `.output/admission.json`。

## fileAdmission（本地审核准入）

`new multiparty.Form({ fileAdmission: { prefixBytes, decide } })` 为自动文件处理
（包括 `form.parse(req, cb)` 隐式开启的 autoFiles）增加可选的异步准入环节；未配置时
行为与上游完全一致，手动 `part` 流不受影响。

- `prefixBytes`：1 到 65536 的整数；`decide`：函数。配置不合法时构造函数直接抛
  `TypeError`。
- 每份文件的已解码正文凑足 `prefixBytes` 后调用一次
  `decide(info, prefix, signal)`；短文件（含空文件）在正文结束时调用。
  - `info`：`{ fieldName, originalFilename, headers }`，`headers` 是独立副本；
  - `prefix`：独立 `Buffer`，审核器修改它或 `info` 都不会影响落盘内容与文件元数据；
  - `signal`：`AbortSignal`，请求中止、解析失败或其它准入失败时取消。
- 同步返回或 Promise 解析为 `true` 接收、`false` 跳过；其它返回值、抛错或拒绝都会让
  表单失败，并保留原始错误对象。
- 判定期间不创建磁盘文件、不缓存整份文件或整个请求；接收后把缓冲的前缀原样补写一次，
  完整正文逐字节落盘，不丢、不重。挂起的判定会对请求施加背压，生产者供给量停在该文件
  前缀与 multipart 头之外约 256 KiB 以内。
- 被拒收的文件仍会读完（后续字段和文件照常处理），但不产生 `file` 事件、不进入成功
  回调的 `files`，而是发出 `fileSkipped(name, info)`。`file` 与 `fileSkipped` 按请求中
  的文件顺序发布，普通 `field` 的顺序保持不变；`close` 与成功回调等待全部准入决定、
  排空和已接收文件写入完成。
- 启用后 `maxFilesSize` 按所有文件的已解码字节累计（含被拒收文件）；恰好等于上限成功，
  超出一个字节按既有 413 / `ETOOBIG` 方式失败。
- 迟到的准入结果在请求已失败后不会再创建文件、发出 `file`/`fileSkipped` 或触发成功
  回调；已发出的流式 `file` 通知无需撤回，不保证整批原子发布。

### 例程

先启动服务：

```sh
node app/server.cjs
```

另开终端运行例程，把响应 JSON 写到指定文件：

```sh
node examples/admission.cjs http://127.0.0.1:8080/upload .output/admission.json
```

index.js 与 LICENSE 原样来自 multiparty。app、fixtures、task_support 和 baseline 是本地服务上下文与运行支架，不是上游源码。
