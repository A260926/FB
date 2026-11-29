这次只覆盖动态类型及全部可达基类都带 vptr 的多态继承图，由 fixture 的生成方保证这个前提；RTTI 描述本身没有足够信息让读取器识别所有非多态基类。含非多态基类的对象不在支持范围内，不能把这类基类首字的普通数据当成损坏 vptr 的证据。

输入仅支持 ELF64 little-endian、ET_EXEC、未压缩无重定位的 PT_LOAD 和 LP64 Itanium 完整已构造的多态对象；不执行映像。ELF 映像来自生产 elf::ELF。为该对象补充拥有型文件持有和有界 PT_LOAD VA 读取；p_filesz 之后到 p_memsz 为零。要求 p_filesz<=p_memsz，文件范围/地址不溢出，各 PT_LOAD 内存区间互不重叠。Region 是对象现场的已知字节片段，互不重叠且与 PT_LOAD 不重叠；允许相邻片段拼接一次读取。输入错误返回 invalid，不靠主机指针解引用目标地址。全域地址是 uint64_t 字节地址，带符号位移用有溢出检查的地址运算。

Kinds 给出三种 RTTI 对象自身 vptr 的数值，互不相同；只比较它们，不解引用。source_subobject 指向带 vptr 的子对象。其 vptr[-2] 为 int64 offset-to-top，vptr[-1] 为最派生 RTTI。RTTI 对象 +8 为 NUL 结束的 mangled name 指针，最长4096字节；class 无基类，si 的 +16 是零偏移公开非虚基，vmi 的 +16/+20 是 uint32 flags/count，+24 起每项是 uint64 base_type 与 int64 offset_flags，低位1=virtual、2=public，算术右移8得到有符号位移。未知 kind 为 incomplete。最多4096个直接基类；可达 RTTI 继承环、超限名称、溢出及矛盾现场为 invalid。

先恢复完整对象和动态 RTTI，再实例化基类图。非虚边的偏移相对当前父子对象；虚边的偏移先定位当前父对象 vptr 的槽，读 int64 位移后相对当前父对象求虚基地址。各子对象 vptr 的 top/RTTI 必须与根现场一致。节点按 (typeinfo,address) 确认物理身份，保留所有直接边；共享虚基节点只有一份，重复非虚基不同地址各留一份。public_from_top 是仅经 public 边从完整对象可达的最小不动点，根本身也公开。一个节点先经 private 边到达、后经 public 边到达，后代也必须重新传播。不把名字相等当成 RTTI 身份相等。

Result.nodes 按 (address,typeinfo) 升序，edges 按 (parent,child,is_virtual,is_public) 排序并去除重复的同一条物理描述；同一描述的全部读取证据保留。每条边 evidence 包含 RTTI base 描述的源地址和字宽；虚边额外包含当前父对象 vptr 与位移槽；space 为 elf 或 snapshot。missing 记录无法读取的地址和请求宽度。candidates 为 typeinfo==wanted_typeinfo 且 public_from_top 的节点下标，按地址排序。恢复图可以保留 private 节点及已知边，不能把 private-only 基类列为公开候选。

任何可达边缺字节、未知kind或 max_nodes 用尽，status=incomplete，保留已证明部分。至少两个公开目标子对象可证明 ambiguous；少于两个且 incomplete 必须 unknown；complete 时0/1/多候选对应 none/unique/ambiguous。结构矛盾优先 status/verdict=invalid，不能借未读分支冒充完整结果。读取数据全由输入拥有，Result 的节点名称/边/证据独立于 ELF 和 Region 的寿命。查询失败后可对同一个 ELF 再做正常查询。不要实现主机 dynamic_cast 或构造/执行目标对象。

实现落在 src/rtti_inspect.cpp，经生产 include/elf.hpp 的映像路径访问；task_support/api_consumer.cpp 不得复制分析逻辑。新增 tests/rtti_cases.cpp 用 task_support/check.h 注册 graph、virtual、unknown、compatibility 四组，每组用 TASK_CHECK，不能另写 main。驱动与检查一起用 C++17 编译。新增 examples/rtti_demo.cpp 调 inspect_object，检查共享 A 的地址后输出 RTTI_DEMO top=0x90000000 shared_A=0x90000030。示例可以使用 fixture.hpp；输出由命令每次清除后重新生成。
