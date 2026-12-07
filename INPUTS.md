# 剧场提示控制台的跟随链与现场跳转：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- cue.changes是增量，缺属性继承，{release:true}恢复show.defaults。stateAt只按剧本前缀计算，不采纳运行状态。
- HOLD暂停follow剩余时间；GO/跳转事件有eventId及运行generation，设备回执需匹配generation与cueId。
- override独立于tracking，释放override按当前cue重算跟踪值，不恢复旧快照。

## 顶层字段

- `show`：对象，字段 defaults, cues。
- `deviceReplies`：数组，共2项。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
