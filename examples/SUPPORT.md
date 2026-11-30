# 布局比较模块支持范围

`src/layout/layout_compare.{hh,cc}` 通过随树提供的 libdwarf 只读读取两份
ELF 中的 DWARF 信息，比较两个根类型的**实际内存布局**，不依赖类型名、
DIE 编号或成员声明顺序，不执行镜像、不附加目标进程、不调用外部调试器。

## 输入

- 两个只读 ELF 文件路径，以及各自 `.debug_info` 节内根 DIE 的字节偏移
  （十进制或 `0x` 十六进制）。
- 两份对象的身份完全独立：即使两个局部/全局偏移数值相同，也不会被当作
  同一个类型；引用解析复用 libdwarf，支持同 CU 的 `DW_FORM_ref4` 与跨 CU
  的 `DW_FORM_ref_addr`。

## 已支持的对象与 DWARF 范围

- 未压缩、已链接的 ELF32/ELF64，大小端均可；地址宽度取自所属 CU。
- 仅 DWARF4 普通 `.debug_info` 编译单元，多 CU。
- 类型 DIE：`base_type`、`structure_type`、`union_type`、`pointer_type`、
  `array_type`/`subrange_type`、`typedef`、`const_type`、`volatile_type`、
  `restrict_type`。typedef 与限定符对布局完全透明。
- 普通成员、数组以及新旧两种位域编码都会先归一为"相对对象起点的位坐标 +
  位宽"，再参与匹配：
  - 新式：`DW_AT_data_bit_offset` + `DW_AT_bit_size`；
  - 旧式：`DW_AT_data_member_location` + `DW_AT_bit_offset` +
    `DW_AT_bit_size`，存储单元优先取成员 `byte_size`，否则取目标类型大小；
    小端按 `location*8 + storage_bits - bit_offset - bit_size`、大端按
    `location*8 + bit_offset` 计算。
- 指针可递归（包括自环、交替节点和共享节点），无 `DW_AT_type` 的指针按
  指向 void 处理。
- 数组比较有序维度数与每维计数（`count` 或 `lower_bound`/`upper_bound`，
  两者并存时必须一致）以及元素类型。
- 结构与联合保留成员重数，按位坐标、位宽和目标类型求保持重数的完整双射；
  联合允许重叠，零大小成员也不会因重叠被合并。结构与联合互不视为等价。

## 明确不支持（结果为 indeterminate，而非误判）

- 声明而无定义的类型、缺少必要 `byte_size` 或数组界限的类型；
- 合法但当前不支持的 tag，以及成员位置表达式（`DW_FORM_exprloc`）；
- 继承与虚基类、补充对象（supplementary object）、类型签名单元
  （`.debug_types`/split DWARF）、运行时位置表达式求值、动态数组。

未知部分只在它确实挡住完整证明时让结果成为 `indeterminate`；同一根下
确定的不相容不会被旁边的未知成员掩盖。

## 硬错误（抛 `std::runtime_error`，带来源信息）

损坏的 DIE 引用、坏节、纯按值（或别名）类型环、布局算术回绕、位宽超出
存储单元、成员超出容器、新旧位偏移互相矛盾、数组负数/溢出维度等。
错误信息包含文件路径、根 DIE 与出错 DIE 偏移；一次查询失败不保留任何
共享状态，后续查询照常工作。

## 输出

`dwarf_layout::Comparison` 给出 `compatible` / `incompatible` /
`indeterminate` 三态之一，以及至少一条 `Witness`（compatible 除外）：
`path` 从 `root` 起以成员原始声明索引、`/array`、`/pointer` 描述关系
位置，`left_die`/`right_die` 是各自节内来源偏移，`reason` 区分
`kind`/`size`/`encoding`/`bit-range`/`member-matching`/`unsupported` 等
原因。同参数重复查询与左右反向查询的最终结论一致。
