# 国际化消息的富文本占位与复数预览：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- 语法固定为ICU子集而不是完整标准实现；apostrophe采用两个单引号表示一个字面单引号，单引号包围的内容均按字面文本，未闭合时报错。
- plural先匹配原n的=n，再按n-offset选Intl类别，#属于最近plural且按locale格式化。select按字符串键匹配，缺项取other。
- slots只声明可用名称及安全DOM标签映射；nodes.tag.name保留槽名称而不是实际HTML标签名。

## 顶层字段

- `messages`：对象，字段 en, ru。
- `values`：对象，字段 n。
- `slots`：对象，字段 b。
- `variableTypes`：对象，字段 n。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
