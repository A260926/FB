# 字节码入口契约

新增公开声明：

```c
mjs_err_t mjs_validate_bcode(const void *data, size_t len, size_t *bad_offset);
mjs_err_t mjs_exec_bcode(struct mjs *mjs, const void *data, size_t len, mjs_val_t *res);
```

`mjs_validate_bcode` 不需要 VM、不执行输入、不修改输入；成功返回 MJS_OK 且 bad_offset（非 NULL 时）为 SIZE_MAX。失败返回 MJS_BAD_ARGS_ERROR（内存不足可为 MJS_OUT_OF_MEMORY），bad_offset 为相对 part 起点的字节偏移。NULL/空、过短 header 的位置为 0；操作数截断/溢出指向所属 opcode，非法边指向发出边的 opcode，状态冲突指向合流指令，header/map 错误指向坏字段起点。诊断顺序固定：先地址递增解码整个 part，再以递增指令偏移驱动状态分析。输入不支持的 opcode 也拒绝，不能按 NOP 处理。enum 中存在但执行器未实现的 OP_JMP_TRUE 不接受。OP_FOR_IN_NEXT 也明确拒绝，包括不可达区：mjs_next 会把迭代器解释为原生 property 指针，本次不增加其来源证明，因此 for-in 编译产物不在新装载入口的接受范围；原 mjs_exec 不受此限制。

part 使用现有 mjs_parse 产物，不发明第二种格式：OP_BCODE_HEADER 后为三个本机 mjs_header_item_t（TOTAL_SIZE、BCODE_OFFSET、MAP_OFFSET，以枚举实际次序为准），偏移基准是 header opcode 后第一个字节；文件名在 header 与代码间且须有终止 NUL；total_size + 1 等于 len，代码区不与映射重叠。映射为长度 varint 后的 offset/line varint 对，全部落在边界内，line 正值、每项 offset 对应代码范围；保持生产编译器给出的记录顺序，允许 offset 相等或回退，不排序去重，也不把非单调记录视为损坏，不能读到 len 外。整数操作数沿用上游的 uint64 varint 编码及 int64 解释，允许其正常负数编码；长度、跳转及函数相对地址须先检查算术再转换，不接受溢出后截断。不能给 cs_varint_decode_unsafe 一个未经证明完整的区域。

必须解码代码区全部指令，包括不可达区；字符串/浮点文本、EXPR 子操作码、SET_ARG 两个变长字段、LOOP 两个相对量都检查完整性。数值文本只接受既有编译器生成的合法数值表示。只在代码区起点及 OP_PUSH_FUNC 引用的目标开函数根；所有目标必须是指令开头，函数入口不可落进操作数、header 或映射。按上游 PUSH_FUNC 的相对量计算真正入口（注意执行器调用时的 -1 和循环递增），不要把函数引用点本身当成入口。按每个根的可达图确定所属指令；一条可达指令不能同时属于两个根，普通跳转与自然落下不得进入另一个函数根的可达指令。跳过嵌入函数体的正常 JMP 允许。每个函数根独立验证，函数之间通过 CALL 摘要连接，允许递归，不通过静态展开调用树限制递归深度。

状态包含数据栈相对高度、嵌套 OP_ARGS 所保存的数据栈位置、作用域相对深度和活动 LOOP 记录（break/continue 目标及保存的作用域深度）。函数的调用者前缀视作不可消费的基底；SET_ARG 只在函数根可达区允许，参数个数不足的行为沿用 mjs_arg 返回 undefined。CALL 要求匹配 ARGS，保留函数位置的一个结果并丢掉实参区域，允许参数表达式内有嵌套调用。分支状态须按真正边语义计算：JMP_FALSE 的两条边不是统一净栈效应，neutral 跳转要有栈顶而不弹出。合流时上述状态精确一致；回边必须稳定，不允许每绕一轮累积栈项/ARGS/LOOP。BREAK 弹出一个 LOOP 并恢复它保存的作用域，CONTINUE 保留 LOOP 并恢复作用域。禁止逃逸当前函数循环、DEL_SCOPE 弹掉继承基底、根入口 RETURN/SETRETVAL、未配对 ARGS 到终止点、函数落进 EXIT 或主入口落进 RETURN；普通程序运行时类型错误仍由原解释器处理。函数以 RETURN 终止，顶层以 EXIT 终止；函数返回时运行时按其 call frame 恢复作用域/循环，这部分不能误当成必须手写 DEL_SCOPE 的限制。静态不可达区只做结构检查，不凭空施加栈初值。

限长 1 MiB、代码指令 65536、同时嵌套 ARGS/LOOP 各 256、相对数据栈高度 65536、局部作用域深度 256。超限受控拒绝，不能死循环或靠运行输入来求状态。验证资源与字节数/指令数有界；不要求证明程序终止，不执行损坏输入来验证它。

`mjs_exec_bcode` 验证通过后复制原字节，在逻辑 len 之外额外保留一个 NUL 哨兵（不计入 header 长度，供现有文本数值读取安全终止），作为新的 owned part 加入既有 VM，并走既有执行器；失败时 res 为 undefined，VM 错误可更新，但原 part 数、bcode_len、全局对象和 data/call/arg/scope/loop 栈内容及长度保持。验证成功但程序自身出现动态错误时沿用 mjs_exec 的原有运行错误约定。成功调用结束后，输入的任意修改/释放都不影响已加载函数；正常装载的函数可与已有脚本互调。此入口只提供结构与栈纪律保障，不提供 FFI、内存映射 API 或宿主副作用的隔离。

新增 checks/bcode_verify.c 导出 task_cases/task_case_count，不写 main，使用 TASK_CHECK。decode 组含正常编译产物、逐位置截断、溢出 varint、跳进字符串内部、坏映射和未知 opcode；flow 组含分支缺值、嵌套参数标记合流、循环首次入边/回边、break/continue 恢复、未调用函数体错误，以及正常短路/嵌套调用/递归、for-in 受控拒绝；ownership 组含输入释放后再次调用、已有 part 后加载、拒绝后旧函数与全局值不变。损坏字节只交给验证器或受验证的装载接口。正常接受项要执行并断言具体值。task_support/map_baseline.c 中的单行、简单多行与条件跨行普通 for 均须验证通过、复制装载并分别断言结果为 3；第三项包含真实非单调映射。坏映射对照使用截断的 offset/line 对、超出代码范围的 offset 或非法行号，不能仅把合法记录换序当坏输入；仍核对原约定的稳定 bad_offset。请记录本模式局限，保留现有 src/mjs_sources.mk 中的生产源。
