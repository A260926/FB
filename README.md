npm start 打开 http://127.0.0.1:8081/ 。初始应用使用原样Resumable.js和Node样例分片存储，server/legacy-store.mjs仅用Node标准库替代Express/multipart适配层，octet模式无需额外依赖。
node tests/baseline.mjs跑真实HTTP乱序分片、探测与拼接；临时数据使用独立系统目录。新增需求与公开契约见CONTRACT.md，未来node task_support/target.mjs。Node 22.13+，零npm依赖，浏览器为查看页面的运行时。
原样上游resumable.js、Node示例（改后缀.cjs以保留CommonJS）及MIT许可证在vendor，其余是自建初始应用与检查支架。
