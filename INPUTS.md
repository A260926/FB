# 家居场景的互锁与冲突解释：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- snapshot.values键是传感名；all/any条件只支持eq/ne/lt/lte/gt/gte，值缺失为unknown。
- interlocks列出的布尔属性最多一个true；整条规则退出后重评，若剩余候选同级冲突则保留冲突不发相关动作。
- 重评以(snapshot.revision,rulesVersion)为身份，override期限使用snapshot.at；没有新的身份但期限跨越也需要在tick事件更新at重评。

## 顶层字段

- `snapshot`：对象，字段 revision, at, values。
- `rulesVersion`：int。
- `rules`：数组，共2项。
- `devices`：对象，字段 hvac, lamp。
- `overrides`：数组，共0项。
- `current`：对象，字段 hvac, lamp。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。

## 整组淘汰政策

决议采用固定的整组淘汰过程：先选各属性最高priority的候选；同属性最高层存在不同值时，冻结该属性并淘汰所有会写该属性的规则，不让低层偷偷接管。检查暂选真值之间的互锁，priority不同则淘汰较低priority的整条规则；同priority则冻结整个互锁组的属性，并淘汰会写这些属性的规则。单条规则自己就同时启用互锁属性时只淘汰该规则并记录内部冲突。每轮同时淘汰，已淘汰规则在本次评估中不得复活，再对剩余规则重新选择，直到稳定；无关且无冲突的规则允许发布。把最终命令叠到current后仍需检查互锁：若旧状态中未被明确关闭的属性造成冲突，淘汰尝试启用另一互锁属性的规则，不自动补发关闭命令。冻结属性在本轮不发命令并保留current。手动接管作为最高优先级候选，但新增接管若与另一个接管互锁则拒绝这次接管请求并保留原接管。
