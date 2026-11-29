# Itanium x86-64 完整对象虚调用解释

仅处理人工给定的良性静态字节，不执行输入机器码，不扫描未知文件或宿主内存，不做漏洞可利用性结论。目标是解释虚表引用及this调整的完整来源链，而非通用反编译器。
公开 include/vcall.h 中的 distorm_resolve_vcalls64 与 distorm_vcalls_free；C聚合结构由实现设计，文档需足够让独立C消费者直接使用。输入：spans={id,va,bytes,size,kind(code/rodata)}；不重叠函数数组={entry,end}；vtables={address_point,slot_count,vcall_prefix_count}；thunk_entries；分析入口数组entries（每个入口单独从初始对象开始）；object_size；step_limit/state_limit/call_limit/thunk_limit。函数范围也须互不重叠，entries与thunk_entries无重复。所有地址为uint64_t，无符号加法须检查不回绕。对象是独立抽象区域 O[0,object_size)，没有真实主机地址，初始 RDI=O+0，其余GPR未知，所有对象字节未知。只允许非构造期、绝对64位指针的Itanium布局；不处理VTT、construction vtable、相对vtable、RTTI类型层次反解或真实C++对象创建。

输出自有报告包含调用证据和终止记录。一次证据至少有顶层路径的指令地址序列及分支选择、匹配的直接调用栈、间接call_pc、对象vptr字段偏移及最近写入PC、vptr读取PC、address_point、header读取来源、slot_index及槽字节来源、slot_entry、this_before、this_after、final_target、每级thunk的调整PC/有符号量/取数地址和来源。每个字节来源用span id+span内偏移+长度表示。resolved/unresolved/malformed/unsupported/budget区分。调用时 this 必须仍为 O+偏移，并与产生该虚表值的对象字段偏移相同，否则 unresolved；不能靠恰好地址相等补造来源。

代码流：Decode64Bits，所有指令调用生产 distorm_decompose，使用结构化opcode/operands/flags/meta，不从格式化文本识别语义。直接CALL只在目标恰好为声明函数入口时进入，保存精确continuation；只有匹配RET实际达到时才能回到该continuation，callee的寄存器和对象字段实际变化带回，不能按ABI猜测它没有修改。允许尾JMP到其他函数入口，不新建返回帧；函数内普通JMP/Jcc按真实目标，Jcc不求条件，先fallthrough后taken，保持路径独立。没有匹配帧的顶层RET结束。递归按工作上限处理，不伪造返回摘要。代码越出声明函数且不是合法尾跳、非法指令或目标落指令中间，给位置诊断。为使指令边界独立于发现次序，输入每个函数范围声明为完整指令序列，可先线性验证全部边界；无效或截断时该函数malformed，不能把无效字节当一条DB接着分析。

普通流支持NOP、64位GPR间/立即数MOV、RIP相对LEA得到常量地址、LEA GPR,[object+常量]、64位GPR ADD/SUB有符号立即数，64位MOV对象字段读写、MOV GPR,[vptr+常量]、对应near CALL/JMP（直接和虚表槽的寄存器或内存形式）、Jcc、near RET无立即数。对象偏移必须在区域内；普通直接调用以逻辑帧处理，不额外模拟机器CALL压栈，不支持显式PUSH/POP或RSP访存。只支持零段基址、64位地址大小，无LOCK/REP；其他已解码形式明确unsupported并结束该路径，不能静默略过。TEST/CMP仅GPR/立即数64位形式可作为不求值的条件生成，标志不需建模。

字段：从常量 address_point 的8字节值写入对象，建立该字段新的虚表来源；从对象读回要保留字段偏移、最近写入PC、读取PC和该表身份。MOV传播这些关联。对象内其他64位写覆盖原值；允许MOV立即数或寄存器的8/16/32位对象写，按真实覆盖范围使所有相交的已知虚表字段失效，不能保留被部分覆盖的旧指针。寄存器8/16/32位MOV使其整个指针/表槽来源失效；32位数值按x86清高位，但本接口不因低位巧合重新建立指针身份。地址来自未知值时不能猜字段，终止为unresolved。所有非对象的数据读取只限声明的rodata，不把只读区写入当成功。未知来源的间接CALL/JMP是unresolved并终止，不假设它会返回。

表：address_point指向第0个函数指针槽；AP-16为有符号小端64位offset-to-top，AP-8是64位RTTI指针（可为0，否则只作为不透明身份），AP+8*i是第i槽。prefix_count声明AP-16之前的vcall offset槽数，合法范围 [AP-16-8*prefix_count,AP-16)。前缀和头不能计为函数槽。descriptor全部字节须来自rodata，且表的声明范围互不重叠，slot_count>0。将表用作对象偏移k处的vptr时必须满足offset-to-top=-k，这里只分析已完成对象。槽索引>=0且8对齐、严格小于slot_count，目标须为声明函数入口。读取header、slot和vcall offset都保留来源；错offset-to-top、数据未映射、非代码目标为malformed。仅MOV [vptr+8*i]得到的目标或同源内存CALL能算虚调用，立即数CALL或随便读一个代码指针不算。

resolved虚调用只解析一次槽入口及this调整，不进入最终虚函数body，也不沿call的返回后继继续：这是该路径的解释终点。若要观察vptr覆盖前后的两次调用，使用两条独立入口，或先用声明为普通直接helper的过程改写字段，再到末端虚调用；不能凭空假定虚函数没有副作用。不同路径即使call_pc/target相同，字段版本或this不同也不能合并。

thunk：只有thunk_entries标出的入口按调整桩解释，其他槽目标就是最终实现。每个thunk必须在声明函数范围内，支持NOP、ADD/SUB RDI,立即数 或 LEA RDI,[RDI+有符号位移] 的静态调整；虚调整支持 MOV scratch,[RDI] 取当前子对象vptr，再 MOV scratch,[scratch+负位移] 取声明的vcall前缀槽，随后 ADD RDI,scratch，最后一个直接near JMP。scratch是RAX/RCX/RDX任意一个，每条按生产操作数验证；也支持 ADD RDI,[scratch+负位移]合并读加形式。vcall offset是有符号64位，不能读成无符号，禁止读AP-16/-8头或越过prefix范围。调整后的this仍须在O区域内。JMP可到下一标注thunk，顺序组合调整，遇相同thunk入口重复为malformed循环；不能将调整次序颠倒，尤其第二级虚调整必须按已调整的this重新取vptr。调整桩出现未知形式unsupported，不能猜最终目标。

上限：step_limit包括预检边界和每次实际解释的普通/thunk指令，state_limit对全部入口累计，包括每个初始状态和新建分叉状态，call_limit是最大活动直接调用深度，thunk_limit是一次虚调用最多调整桩数；都为正，0非法输入。额度不足给带PC和未完成路径的budget，不发布该路径resolved。有限循环必须明确终止。FIFO探索，输入spans/functions/tables/thunks任意排列不改结果。报告按entry、路径地址/分支序列、call_pc排序，完整复制来源、输入释放后可读；失败后新调用无残留，旧 _DInst/_CodeInfo ABI及入口行为保持。

tests/vcall_cases.c 不带main，task_support/check.h中注册fields、contexts、thunks三组，每项TASK_CHECK实际调用公开接口。examples/linux/vcall_audit.c 独立消费者应打印来源并断言一条完整this调整链后输出 VCALL_AUDIT_EXAMPLE_OK；target编译运行它。新增生产C文件放src并进入库原生make目标。只用C99/标准库与原生固定指令表。

布局来源：https://itanium-cxx-abi.github.io/cxx-abi/abi.html 的 Virtual Table Layout 和 Virtual Function Calling Conventions；此接口仅为明确列出的静态子集。
