# 富文本粘贴的格式协商与结构保留：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- JSON树节点字段见样例，target.path按children索引路径，selection.start/end是段落文本Unicode codepoint偏移，target.version必须匹配document.version。
- clipboard.fragment.version=1才兼容本原型；不兼容时给warning后尝试html，再plain。UTF16 DOM位置需要在浏览器边界转换。
- 纯文本表格按换行分行、tab分列；HTML跨格合并不能自动展开，要求用户显式改选plain。

## 顶层字段

- `document`：对象，字段 type, version, children。
- `target`：对象，字段 path, selection, version。
- `clipboard`：对象，字段 fragment, html, plain。
- `tableExample`：对象，字段 html, plain。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
