# 比较语义与接口

将 task_support/layout-api.hh 中的公开声明原样提供在新建 src/layout/layout_compare.hh，实现位于 src/layout/layout_compare.cc，可在该目录拆分其他 .cc。compare 接受两份 ELF 路径和两个 .debug_info 节内根 DIE 偏移，使用现有 libdwarf 读取。它不是按名称搜索类型，不读取目标进程，不执行 ELF，不调用外部调试器或 dwarfdump。返回内容拥有自己的字符串，在内部 Dwarf_Debug 关闭后可继续使用。

范围是未压缩、已链接 ELF32/64、大小端、DWARF4 的普通 .debug_info，多 CU。利用上游解析器处理 ref4 与跨 CU ref_addr，不能把数值相同的局部偏移或两对象的全局偏移视为同一类型。没有补充对象、类型签名单元、继承、虚基类、动态数组或运行时表达式求值。

支持 base_type、structure_type、union_type、pointer_type、array_type/subrange_type、typedef、const_type、volatile_type、restrict_type。别名/限定符透明；名称、DIE编号、声明顺序不参与兼容性。基本类型比较 byte_size 与 DW_AT_encoding。结构/联合比较种类、总大小和完整成员多重集。每个成员由对象起点的位偏移、位宽和目标类型构成；同位移同宽度的多个成员仍保留重数，不能合并。普通成员宽度为目标类型大小乘8，结构和联合均以位布局匹配，成员名不要求相同；结构和联合不同种类不等价。联合允许重叠，普通结构也不因两个零大小成员重叠就合并它们。成员声明顺序的变化不能制造差异。

新式位域用 data_bit_offset 和 bit_size。旧式用 data_member_location、bit_offset、bit_size 及存储单元大小；存储大小优先成员 byte_size，否则目标类型大小。统一成对象起点的位坐标：小端为 location*8+storage_bits-bit_offset-bit_size，大端为 location*8+bit_offset。联合缺省 location=0；非位域结构成员必须有非负常量 location，表达式位置为 unsupported。两种位偏移同时给出时须一致；算术回绕、位宽超出存储单元或成员超出容器报格式错误。地址宽度取所属CU，不从主机指针宽度推导。指针比较实际字节宽度并继续比较指向的类型，无type引用表示void。数组比较有序维度计数及元素类型；count 或 lower_bound/upper_bound可得计数，两种同时存在须一致，缺界限为未知，负数和溢出为格式错误。缺少定义的声明类型是未知，不能当空结构。

递归指针是合法关系，纯按值/别名环为格式错误。定义兼容性为满足上述局部约束的最大递归关系：聚合成员需要存在一个保持重数的双射，每对成员具有相同位坐标、宽度且目标类型相容。因此允许多个候选的匿名联合不能贪心一一配对。根可从一个对象的单一自环对应另一个对象的两个交替节点，只要展开结构相同；不得强制全局节点一一映射。反过来，走过的节点对出现了不意味着它以及依赖它的所有祖先已证明相等，后续深处的标量冲突必须传播到依赖它的联合匹配。

三种结果有严格区别：所有受支持展开都有完整兼容证明为 compatible；即使把所有未知部分都假定相容仍不存在成员匹配为 incompatible；仅未知部分阻止确定证明为 indeterminate。确定不相容优先于同一根下其他未知事实，不能一遇unsupported就直接返回整棵unknown。未知包括声明未定义、缺必要的大小或数组界、合法但不支持的tag/成员位置表达式；损坏引用、坏节、数值回绕和纯按值环抛 std::runtime_error 并包含文件/根或出错DIE偏移。一个查询失败后不污染别的查询。

非compatible结果返回至少一个可解释Witness，path从root开始用成员原始次序的索引、数组元素或pointer说明关系位置；left_die/right_die是各自对象的节内来源偏移，reason区别kind/size/encoding/bit-range/member-matching/unsupported等原因。无序成员无法完美匹配时给出该聚合位置和左右候选索引集合，不能编造一条确定错误配对。输出顺序固定，同参数重复查询和反向查询的最终Verdict一致；不能凭类型名、预存清单、路径名或DIE常数作答。

测试通过独立构造的ELF检查语义，不要求任何特定匹配算法。至少包括：重排匿名联合、存在解但第一个候选错误的配对、必须撤销早期递归候选才暴露的冲突、单节点自环与双节点展开相同、共享节点不应强制双射、未知旁支与确定不匹配并存、大小端等价位域、同CU局部引用与跨CU引用、重复成员重数、一次错误后再正常比较。新增实现和测试均使用C++17标准库与随树libdwarf。
