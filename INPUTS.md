# 标签打印批次的校准坐标与重印身份：公开输入与操作契约

输入为原创合成样例，不代表真实个人、设备、支付或生产记录。

- slotIndex按行优先从0编号，usedSlots只属于sheet.id；标签labels顺序映射到从小到大的空槽。
- transform为SVG约定[a,b,c,d,e,f]，x/y等保持逻辑毫米坐标，打印时只应用一次变换。
- 三点logical/measured各一一对应；不共线且非反射。实际完成打印必须用户确认，浏览器print返回不代表完成。

## 顶层字段

- `sheet`：对象，字段 id, width, height, rows, cols, originX, originY, slotWidth, slotHeight, gapX, gapY, usedSlots。
- `labels`：数组，共2项。
- `calibration`：对象，字段 logical, measured。
- `printable`：对象，字段 x, y, width, height。

fixture-check.mjs只验证样例结构，不实现应用。contract-consumer.mjs固定最小API行为，完整测试、服务与页面由实现者补齐。
