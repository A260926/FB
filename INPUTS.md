# 条件技术手册的章节编号与交叉引用：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- source.chapters是树，children缺省空；when是options布尔表达式；body仅包含文字段落和ref节点。
- 编号按可见树同级从1递增，例如2.1；隐藏父节点不提升后代。ref.fallback是本地有序候选列表，不递归展开目标正文。
- 装配输出和导出绑定source版本及options，不允许输出旧版本混合新段落。

## 顶层字段

- `source`：对象，字段 options, chapters。
- `variants`：数组，共2项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
