# 双开关扫描输入的分组返回与动态禁用：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- tree节点id全局唯一；有children的是组，无children且有text的是叶子。enabled缺省true，组自身disabled会屏蔽后代；组是否可选还取决于至少一个可用后代。
- 逻辑时钟初始为0；每事件先推进到at，tick不额外走步；每开关去抖从上次接受press计时，release只解除held。
- undo仅移除最近提交，不选择当前项；服务端持久化state和文本历史，刷新恢复同一逻辑时钟位置。

## 顶层字段

- `config`：对象，字段 scanMs, debounceMs, root。
- `events`：数组，共7项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
