输入与输出约定

- 接口及数组字段见 src/ofbx_morph.h。getFullWeightsCount 返回 int，getFullWeights 返回 const double*，存储属于原 scene；空数组返回 nullptr。保持文件中 Shape 与 FullWeights 的顺序，不在加载时排序。该扩展只要求源码兼容。
- Geometry 的 getPositions().values_count 是控制点数，values 是基准位置；indices 是面角映射。MorphBake.base_positions 复制前者，targets 每项是同样长度的稠密 DVec3 增量。每个目标独立复制对应 Shape，不能存借用指针。无 BlendShape 的几何合法，targets 和三个权重数组为空，times 仍为 begin/end；此时 tracks 必须为空。零控制点只在无形变且原 GeometryData 空时支持。
- 通道至少有一个 Shape，FullWeights 数量必须相等且首项至少1、相邻差至少1。源 Shape 的顶点数等于索引数，索引唯一且在控制点范围内，允许空 Shape（全零增量）；不转换法线。非法数据在编译入口拒绝，不改变旧加载对该数据的行为。
- tracks 的 channel 必须存在且不重复，每条 keys 非空。time 严格递增，单键轨道为常量，多键轨道以左键 out_slope、右键 in_slope 做三次 Hermite。百分比、斜率、基准位置、增量与阈值必须有限。未提供轨道的通道用原 DeformPercent，仍参与固定目标与权重输出。
- 时间和 begin/end 在[0,1000]，begin<end；每对输入键间隔至少1e-4。坐标绝对值不超过100，百分比与阈值绝对值不超过1e3，斜率绝对值不超过1e3。区间内所有不同真实事件之间、以及事件与不重合源键或区间端点之间的时间间隔至少1e-7；重复根、不同通道的相同事件和端点上的根合法，同一真实时刻只输出一次。相同输入确定地输出严格递增的时间。
- 对通道形态增量 D_i，阈值 f_i，当 f_i<=p<=f_(i+1) 时系数为 D_i*(1-a)+D_(i+1)*a，a=(p-f_i)/(f_(i+1)-f_i)；D_0=0,f_0=0（此虚拟目标不写入 targets）。p<=0 全零；p>=f_last 只有最后目标系数1。不同通道分别计算，最后相加。
- 每个时间有 target_count 个 double 值、入切线和出切线。每个开段内每个通道最多两个目标非零。阈值事件时刻与原键的输出绝对时间误差至多1e-10秒。独立播放与原分段形变比较，位置误差至多1e-8*max(1,该顶点所有目标增量的长度和)，权重绝对误差至多1e-8；有限性需先检查。切线用每个实际开段对应的百分比解析秒导数换算，不能对夹紧区间留下原导数。全局首键的入切线、尾键的出切线为0，其他入/出单独保存。
- times 是区间端点、源键、夹紧域与形态区间事件的有序并集，不附加均匀网格。max_keys 小于2抛 std::invalid_argument；其余 max_keys 为输出时间数预算，预算不足抛 std::length_error；无效选项/数据抛 std::invalid_argument。所有失败保留 out；输入不修改。bad_alloc 保留标准异常，同样不发布半套输出。编译器不保存全局或原场景引用，重复及交错调用独立。
