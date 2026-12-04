# layout_compare 支持范围与语义说明

本目录实现 `dwarf_layout::compare`（公开声明在 `layout_compare.hh`，与
`task_support/layout-api.hh` 完全一致），用于在不依赖类型名、DIE 编号或成员
声明顺序的前提下，比较两份只读 ELF 中两个根类型的实际位布局。详细语义契约见
`task_support/compatibility.md`。

## 输入范围

- 两份**只读** ELF 路径 + 各自根类型在 `.debug_info` 节内的偏移（十进制或
  `0x` 十六进制）。
- 仅处理**未压缩、已链接**的 ELF32 / ELF64，**小端与大端**均可；DWARF4
  普通编译单元（32 位 DWARF 长度格式）。
- 支持一个 ELF 内的多 CU；利用随树 libdwarf 的引用解析：
  - `DW_FORM_ref1/2/4/8/udata` 的 CU 内局部引用（libdwarf 加上 CU 基址后
    得到节内偏移）；
  - `DW_FORM_ref_addr` 的跨 CU 绝对节偏移引用。
- 两个比较对象各自持有独立的 `Dwarf_Debug` 与节点身份表；数值相同的偏移在
  两个对象中绝不视为同一类型，同一对象内跨 CU 的 `ref_addr` 也不会被当成
  CU 相对偏移。
- 不执行 ELF、不加载/访问目标进程、不调用外部 dwarfdump/调试器、不读取
  debuglink 或补充对象文件。

## 支持的 DIE 标签

- `DW_TAG_base_type`：按 `DW_AT_byte_size` 与 `DW_AT_encoding` 比较。
- `DW_TAG_structure_type` / `DW_TAG_union_type`：比较种类（结构与联合不等价）、
  总 `DW_AT_byte_size` 与完整成员多重集。
- `DW_TAG_member`：普通成员与新旧两种位域，统一为“相对于容器起点的位坐标 +
  位宽 + 目标类型”。
- `DW_TAG_pointer_type`：比较实际字节宽度（优先 `DW_AT_byte_size`，缺失时取
  所属 CU 地址宽度，绝不取主机指针宽度），并继续比较指向类型；无
  `DW_AT_type` 表示 `void*`。指针递归按共归纳关系处理。
- `DW_TAG_array_type` / `DW_TAG_subrange_type`：按有序维度计数与元素类型比较；
  `DW_AT_count` 或 `upper_bound - lower_bound + 1`（`lower_bound` 缺省 0）
  可得计数，两者同时存在时以一致的值为准；嵌套数组 DIE 会被展平为有序维度，
  因此 `[3][4]` 的单数组与嵌套数组表示等价。
- `DW_TAG_typedef`、`DW_TAG_const_type`、`DW_TAG_volatile_type`、
  `DW_TAG_restrict_type`：别名与限定符透明，沿 `DW_AT_type` 剥离到具体类型。

名称、DIE 偏移、成员声明顺序不参与兼容性判定；`DW_AT_name` 仅用于人读，不
参与任何匹配。

## 位布局归一化

每个成员落到统一的 `(bit coordinate, bit width, target)`：

- 普通成员：坐标 = 常量 `DW_AT_data_member_location * 8`；宽度 = 目标类型
  字节大小 × 8。联合缺省 location=0；结构成员必须有非负常量 location。
- 新式位域（DWARF4）：坐标 = `DW_AT_data_bit_offset`，宽度 =
  `DW_AT_bit_size`（缺省时回退目标类型宽度）。
- 旧式位域：使用 `DW_AT_data_member_location`、`DW_AT_bit_offset`、
  `DW_AT_bit_size` 与存储单元大小（存储大小优先成员自身
  `DW_AT_byte_size`，否则取目标类型大小）。按 ELF 端序归一：
  - 小端：`coord = location*8 + storage_bits - bit_offset - bit_size`
  - 大端：`coord = location*8 + bit_offset`
- 新旧两种位偏移同时给出时，归一结果必须一致，否则按格式错误处理。
- 所有坐标/宽度运算使用 128 位中间值检查回绕；位宽超过存储单元、成员位范围
  超出容器总大小、数组界为负或溢出、纯按值/别名环均抛 `std::runtime_error`，
  错误信息包含比较参数（两个文件与根偏移）以及出错 DIE 的节内偏移。

## 匹配与递归算法

- 聚合的每个成员是多重集元素；同坐标同宽度的多个成员保留重数，不合并。
- 成员候选边先按已知位坐标/位宽做硬过滤；坐标或宽度缺失的成员作为不确定
  候选并产生 `unknown/unsupported` 依据。
- 聚合匹配使用三值（Ok / Uncertain / Conflict）瓶颈二分图完美匹配：
  1. 存在全部边都确定相容的双射 → 该聚合证明为相容；
  2. 否则存在不含确定冲突（允许未知）的双射 → 不确定；
  3. 否则任何双射都含确定冲突 → 不相容，并输出聚合位置、左右候选索引集合与
     按布局键分组的候选集合，以及各候选边上的具体冲突依据。
- 递归指针通过活动节点对栈闭合共归纳环：一个对象的单节点自环可以对应另一
  对象的两个交替节点，不要求全局节点一一映射。所有候选边的深层检查都独立
  完成；深处的标量冲突会使对应候选边变为 Conflict，从而使依赖它的联合/聚合
  匹配重新判定（不存在“第一次候选看起来可行就固定”的贪心）。
- 每次 `compare` 调用拥有独立的模型、缓存与求解状态；抛异常后局部 libdwarf
  句柄由 RAII 关闭，不污染后续查询。

## 三种结论

- `compatible`：所有受支持展开都有完整的确定兼容证明，`witnesses` 为空。
- `indeterminate`：没有确定冲突，但未知事实（未定义声明、缺失大小/数组界、
  不支持的标签或运行时位置表达式、签名单元引用等）阻止完整证明；返回至少一
  条带路径与双方 DIE 偏移的 Witness。
- `incompatible`：即使把所有未知部分假定为相容，仍不存在满足约束的成员双射
  或存在确定的 kind/size/encoding/bit-range 冲突；确定冲突优先于同一根下的
  未知旁支。Witness 的 `path` 从 `root` 开始，使用成员原始次序索引
  （`member[i]`）、数组维度/元素（`array[k]`、`array[]`）与
  `pointer` 关系段；`left_die/right_die` 是各自对象 `.debug_info` 内的来源
  偏移，`reason` 以 `kind/size/encoding/bit-range/member-matching/unknown/
  unsupported` 等关键词开头并附细节。输出按确定性遍历顺序去重；同参数重复
 查询与反向查询的 Verdict 一致。

## 明确不支持（遇到时产生 indeterminate 依据，或在输入损坏时报错）

- C++ 继承与虚基类（`DW_TAG_inheritance`、`DW_AT_virtuality`）：聚合中出现
  即标记 unsupported。
- 补充对象 / `.dwo` / debuglink 分离调试信息：不跟随、不加载。
- 类型签名单元 / `.debug_types`（`DW_FORM_ref_sig8`、指向
  `.debug_types` 的引用）：标记 unsupported。
- 运行时位置表达式（`DW_FORM_exprloc`/block 形式的
  `DW_AT_data_member_location` 等）：不求值，对应坐标记为未知。
- DWARF5 及以上、压缩节（zlib/zstd）、非 ELF（Mach-O/PE）、重定位目标文件
  （`ET_REL`）等超出本模块读取范围。
- 动态数组（运行时边界）、`DW_OP` 表达式求值、模板/宏等不参与布局判定。

## 构建与验证

```sh
bash task_support/run.sh target   # 构建随树 libdwarf，编译 src/layout/*.cc，
                                  # 编译并运行 test/layout_compare_contract.cc
bash task_support/verify.sh       # 上述全部 + 固定接口消费者 + 示例实际运行
```

示例：

```sh
.task-build/layout_compare .task-build/base.elf 20 .task-build/base.elf 20
# 输出: compatible
.task-build/layout_compare .task-build/base.elf 12 .task-build/base.elf 51
# 输出: incompatible
```

实现与测试均使用 C++17 标准库与随树提供的 libdwarf（静态库），不新增包依赖。
