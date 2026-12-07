# 运输箱有限候选铺装与质心约束：公开输入说明

原创合成有限样例，不代表真实设备或行业标准。

box.balance是允许质心落入的闭矩形；blocked和物件占地是半开矩形。candidateIndex为原候选数组从0开始下标。fixed是itemId到candidateIndex的对象，不能暗改boxId。gap只约束物件之间，不自动增加箱边距；group配对不相容时两组任何物件不能同箱。最多8物件/每物件6候选/4箱，整数坐标，质心使用未舍入数值。boxesUsed是非空箱数量。

fixture-check只证明输入可读；contract-consumer给最小行为见证，应用实现与完整测试待开发。
