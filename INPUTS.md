# 合成票制的换乘组合与服务日封顶解释：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- minute是从虚构第0日00:00起的整数分钟，不含实际时区；serviceDay=floor((minute-serviceDayStartMinute)/1440)。
- 票覆盖连续乘次，窗口严格小于起始minute+windowMinutes；所有乘次恰被一张票覆盖，不允许重叠或遗漏。
- dailyCap仅累计capEligible票实收；不合资格票不占额度。total是封顶后全日收费，capApplied是票原价和减去total。
- 样例前三次bus原价300+220，封顶减20，再加express450，总价950；前两bus是局部贪心反例：220+220高于transfer300。

## 顶层字段

- `serviceDayStartMinute`：int。
- `dailyCap`：int。
- `products`：数组，共3项。
- `rides`：数组，共4项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
