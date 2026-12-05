Node.js >=24.0，直接运行 node support/baseline.mjs 可检查现有生产功能。
测试可从 ../support/dom.mjs 导入 document、window、hyperform、closeDOM；它安装源码加载钩子并创建 Happy DOM。测试末尾 await closeDOM()。
node support/run-target.mjs 会执行新增的 test/dynamic-radio.test.mjs；支持 node:test 的 test/describe 和 node:assert/strict，不需安装依赖。
上游 src 原样保留，support 为运行支架；vendor/node_modules 是固定发布包的运行文件及许可证。没有联网安装步骤。

随附 DOM 明确不支持 HTTPS fetch（同步/异步），未使用的证书素材已移除；可用 node support/dom-capabilities.mjs 观察拒绝和零传输调用，正常表单功能不使用 fetch。
