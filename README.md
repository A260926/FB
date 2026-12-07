# 文稿表单服务
Node.js 22+，运行依赖已随node_modules固定，原许可证保留，无需npm安装。现有 `node tools/baseline.mjs` 验证真实两页PDF表单：2个逻辑字段、5个widget、Parent/Kids、Off状态和HTTP下载。`node examples/template.mjs` 生成可打开的初始PDF与manifest。

`node app/server.mjs` 启动 http://127.0.0.1:8080 （PORT可覆盖），当前可下载全未选模板；新增增量会话接入后，同一页面通过/api/update保存选择并下载当前PDF。系统PDF阅读器可查看和填写文件。作者未实测阅读器交互，不能把对象字典断言当成真实交互测试。

需求协议见docs/forms.md。实现后运行node tools/verify.mjs，执行新增Node测试、独立API/HTTP消费者及新例程，核对真实PDF对象和xref、清理旧输出、拒绝零测试或skip。tools/inspect.mjs只用于检查生成格式，不含新功能实现。

upstream/lib来自固定PDFKit提交，node_modules/pdfkit/js/pdfkit.js是同提交npm发行构建并由app/pdf.mjs实际加载。若改库核心须同步实际加载构建；可在应用层实现会话。app、fixtures、tools、docs和模板例程是作者新增的正常初始应用上下文，不是上游源码。没有app/form-session.mjs实现。

原依赖许可保留，包括标准字体AFM的Adobe版权标记；fontkit/brotli/dfa发行包仅提供MIT声明，third_party_licenses保留声明来源并附SPDX标准MIT文本，不伪造缺失版权人/年份。

新增回归测试 test/forms.test.mjs 导出非空 cases 数组，项只能包含 name 与异步或同步 run(check)。每例必须用固定 check.ok/equal/deepEqual/throws 作实际断言；零断言、吞掉失败断言、skip/todo、提前退出或缺完成消息均失败。node tools/verify.mjs 运行固定驱动，不从 stdout 自报计数。
