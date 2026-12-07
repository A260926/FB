Folio 文档发布工作台

运行 node app/main.js，浏览器打开 http://127.0.0.1:8080 。Node >=22，无需 npm install。
node tests/baseline.cjs 会启动真实 HTTP 服务及 worker 线程，发布 fixtures/handbook.json 并核对页面内容、版本及磁盘历史。

app/store.js 使用写临时文件后 rename 保存整份状态。每个文档有递增 revision 和 owner；手动编辑会清除 owner。JobService 中的 publish 适配器可以异步完成，不能假设 worker 完成就代表页面已经发布。
vendor/workerpool/src 原样来自 josdejong/workerpool，Apache-2.0，来源见 vendor/workerpool/LICENSE；应用与运行支架为本地新增的 MIT 代码。
