# 接缝的公开输入契约

原创折线和比例限制，不声称符合任何现实品牌或工艺标准。

a/b.points为有向折线坐标，notches.distance是从该侧起点累计的弧长；matches按稳定notch id配对。direction=reverse时A距离增加对应B距离减少，不是把B坐标的x值取负。B.segments的from/to使用B原始递增弧长，比例是新长度除原长度。

每段weight>0且0<minRatio<=maxRatio，preferredRatio必须有限。所有segments连续覆盖[0,B总长]，每个配对缺口正好落在细分边界上。每个缺口区间独立约束总长，但区间内所有细分段联合优化，不能独立clamp后留下总长误差。

mapSeamPosition只查询[0,该侧总长]，边界可取等，side只能a/b。fitSeam错误时segments/knots为空；UI保留旧成功计划属于UI状态，不能把旧计划塞进错误结果冒充当前成功。

样例A总长10，B总长12，反向配对0↔12、5↔6、10↔0。所有B段原长3且权重/偏好相同，固定消费者只检查总长度、界限和对应位置，不含求解器实现。
