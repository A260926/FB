npm start 提供可查看的离线巡检页面 http://127.0.0.1:8080/ 。现有单草稿提交与服务端幂等处理为初始上下文，新增功能见CONTRACT.md。
node tests/baseline.mjs 只验证真实HTTP生产服务与正常fixtures，不代表浏览器恢复交互已验证。node task_support/target.mjs 是未来完成后的浏览器入口，使用系统Chrome，CHROME可指定路径；需要补充的测试和例程在CONTRACT.md。Node 22.13+，零npm依赖。
vendor/idb-keyval/index.ts为上游原样源码，index.js由Node内置stripTypeScriptTypes去类型生成。Apache-2.0；应用、服务端与支架为作者初始上下文，不是上游代码。
