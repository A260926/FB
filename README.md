Folio 文档发布工作台

运行 node app/main.js，浏览器打开 http://127.0.0.1:8080 。Node >=22，无需 npm install。
node tests/baseline.cjs 会启动真实 HTTP 服务及 worker 线程，发布 fixtures/handbook.json 并核对页面内容、版本及磁盘历史。
node task_support/run.cjs target 运行固定 HTTP 消费者、tests/undo.cjs 的三组撤回检查、examples/undo.cjs 与正常发布检查。

POST /api/jobs/:id/undo（空请求体）撤回整批：running/completed/interrupted/failed 均可请求，未知任务 404。
撤回先停止接纳该任务的新页面，已接纳的异步发布会收完再补偿；任务经过 undoing，成功为 undone（published 为 0，total 与 changes 保留），
任一页被手动编辑、删除或被另一批覆盖则 409 且状态为 undo-conflict，conflicts 按 id 排序，整批不改动。检查与回退在同一个 Store.transaction 内完成，
重复或并发撤回返回同一结果且不产生新版本；正常重启后历史与撤回状态保持一致。

app/store.js 使用写临时文件后 rename 保存整份状态。每个文档有递增 revision 和 owner；手动编辑会清除 owner。JobService 中的 publish 适配器可以异步完成，不能假设 worker 完成就代表页面已经发布。
vendor/workerpool/src 原样来自 josdejong/workerpool，Apache-2.0，来源见 vendor/workerpool/LICENSE；应用与运行支架为本地新增的 MIT 代码。
