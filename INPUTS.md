# 实时无障碍播报的打断与语义合并：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- notice以entity+revision判断新旧，id是该版本通知身份；同优先级不同entity按到达顺序等待。
- 每次speak分配新的utteranceId；done是模拟/人工事件，只影响当前相同utteranceId，没有浏览器读屏完成回调。
- source=form且errorId出现在focus.describedErrorIds时抑制该版本；focus变化不补播已抑制版本。

## 顶层字段

- `notices`：数组，共4项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
