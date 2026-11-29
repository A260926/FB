# Windows x64 展开声明的指令一致性审计

这是静态验证接口，不接受真实栈快照，也不恢复崩溃调用栈。输入字节不执行。
新增公开头 inc/bdx86_unwind_audit.h；入口 NdAuditWin64Unwind，释放函数 NdFreeUnwindAudit。
C 参数结构由实现设计并在头文件说明；必须支持输入数组 span={id, RVA, bytes, length, executable}、RUNTIME_FUNCTION 数组 {BeginAddress, EndAddress, UnwindData}、每函数指定的 epilog 起点 RVA、布尔 body_contract_declared、全局 step_limit。RVA 为 uint32_t，所有区间半开；span 不重叠，输入视为已解包的映像，零填充不自动补足。地址只用于精确取字节，不实现 PE 文件布局解析。

输出独立拥有的报告：函数范围、每个 prolog 指令边界的比较结果、每个 epilog 指令边界的比较结果、诊断数组。每项至少含 function_begin、pc、unwind_rva、slot_index、kind；slot_index 不适用时用 SIZE_MAX。kind 包括 match、mismatch、unknown、malformed、unsupported、budget。unknown 用于调用者没有声明所需 body 约束或结果仍来自未知 body 值；与已确定的错误来源 mismatch 分开。mismatch 还给出 register 或 rsp、期望和实际的相对栈偏移/入口寄存器来源。报告不含借用输入指针。顺序按 function_begin、pc、unwind_rva、slot_index、kind 排序；重复调用无共享可变状态。整个报告只要存在非 match 就不可称为一致。

只支持 Win64 UNWIND_INFO version 1、flags 为 0 或 CHAININFO(4)，以及整数非易失寄存器 RBX/RBP/RSI/RDI/R12..R15。RSP 单独跟踪。头四字节是 version:3/flags:5、SizeOfProlog、CountOfCodes、FrameRegister:4/FrameOffset:4。代码槽为 CodeOffset:uint8、UnwindOp:4/OpInfo:4；后续扩展槽是小端 uint16。主操作 CodeOffset 降序且必须对应实际指令结束边界。CountOfCodes 包含扩展槽，尾部按偶数槽填充。CHAININFO 尾部是三个小端 uint32 的父 RUNTIME_FUNCTION；允许多级无环共享父记录，父记录必须和表中一项完全一致，不能用只同地址的另一条记录替代。函数范围不重叠，不要求父子代码连续。
支持 UWOP_PUSH_NONVOL(0)、ALLOC_LARGE(1, OpInfo=0/1 分别用一个槽乘8/两个槽原值)、ALLOC_SMALL(2, size=OpInfo*8+8)、SET_FPREG(3)、SAVE_NONVOL(4, 一个槽乘8)、SAVE_NONVOL_FAR(5, 两个槽原值)。FrameOffset 乘16。其他版本、handler flags、XMM 和 machine frame 明确 unsupported；槽截断、引用环、非法寄存器/保留 OpInfo、溢出、CodeOffset 越界为 malformed。父记录的 frame register/offset 必须一致；子片段可新增 SAVE_NONVOL，不再 PUSH/ALLOC/SET_FPREG。

每个函数的 [BeginAddress, BeginAddress+SizeOfProlog) 只能包含直线 prolog。支持 NOP、PUSH 非易失寄存器、SUB RSP 正常数、MOV [RSP+disp] 或 [frame+disp],非易失寄存器，以及 MOV frame,RSP / LEA frame,[RSP+disp] 的建立帧形式。内存保存宽度必须为64位；除建立帧外不允许改写非易失寄存器。所有指令由 NdDecodeEx 解码，不能从格式化文本或 opcode 字节模板推断语义。主记录从入口状态开始；子记录从父记录完整 prolog 的状态开始。没有动态 alloca。整数运算按可检查的有符号相对栈偏移，不允许溢出。未知指令是 unsupported，坏解码是 malformed。

入口 RSP 记为0，每个非易失寄存器的原值各有独立身份，返回地址在入口栈偏移0。比较含入口边界及每条已完成指令之后的边界：该 PC 只有 CodeOffset <= PC-BeginAddress 的当前记录主操作生效，父链记录完整生效。记录宣称的栈分配、frame 关系和各入口寄存器保存位置必须同时与代码一致，不能只比较最终栈大小。SAVE 的偏移相对于相应片段建立的固定分配区；父链的固定区不能随逆向撤销动作漂移。不同寄存器同槽覆盖必须能暴露 mismatch，不能把保存事件当作永不失效的记录。

每个给定 epilog 起点必须是调用者明确指定的正式 epilog 起点，不自动识别全函数 epilog，也不执行 body。支持的实际 Win64 子集为：先可选一个 ADD RSP,正值 或 LEA RSP,[声明的frame寄存器+disp]，再零个或多个 POP 非易失寄存器，最后 RET（无立即数）。没有分配区时可直接从 POP 或 RET 开始；无frame时不接受 LEA RSP,[RSP+disp]。MOV 内存恢复、NOP、跳转结尾、重复栈调整、调整夹在POP之间及其他可解码但超出这个文法的序列明确 unsupported，不得将其标作合法epilog。MOV恢复可以合法出现在正式epilog之前，但该前缀不在本接口的分析范围；不以它证明整个函数错误。坏解码、给定起点不在函数范围或落到已知指令中间为 malformed。

body_contract_declared=true 是调用者的公开前置条件声明：未读body保持完整prolog后的固定RSP/已建立frame关系、所有保存槽与入口返回槽不变，并保持没有声明保存的非易失寄存器；没有动态alloca。报告记录这些假设，不宣称已验证body。false或未声明时仍可审计prolog，但epilog产生unknown，不能报整个函数一致。进入epilog时保存槽保留独立的入口寄存器身份，已声明保存的每个非易失寄存器当前值替换为它自己的新body未知身份；只有已建立frame寄存器保留已知frame地址关系，不能因为prolog没有改RBX就假定body后RBX仍是入口值。epilog已执行前缀产生实际中间状态，每个边界从该状态核对剩余恢复序列；不把每个中途边界重新置回完整prolog状态。末尾RET应取入口返回槽0，RET后RSP=8。恢复为已知其他入口寄存器/错误槽或错误RSP为mismatch；仍含body未知身份、因而不能保证恢复原值的寄存器为unknown。完整展开声明一致、body前置条件已声明且所有入口寄存器和RSP均被证明恢复，才可报epilog match。该结论限于声明的body假设与受支持序列，不是完整函数正确性证明。

step_limit 统计实际处理的一个主展开操作或一条机器指令，扩展槽与padding不另计；0 不开展分析。共享父记录可缓存，但每次实际处理仍按规则计费。额度用尽后保留已有结果和带当前位置的 budget，不能输出完整一致；报告声明步数不得超过上限。同输入、同上限结果稳定。

tests/unwind_audit_cases.c 用 task_support/check.h 注册 prolog、chains、epilog 三组，每项实际 TASK_CHECK，生产实现进入原 CMake bddisasm 库。epilog组还需覆盖保存寄存器缺少恢复得到unknown、没有body声明得到unknown，以及MOV/NOP恢复得到unsupported。提供 examples/unwind_audit.c，main 中实际调用公开接口、检查正常与不一致结果后打印 UNWIND_AUDIT_EXAMPLE_OK；target 运行链应编译运行它。仅 C、标准库、CMake 与随附源码。

格式依据：https://learn.microsoft.com/en-us/cpp/build/exception-handling-x64 和 https://learn.microsoft.com/en-us/cpp/build/prolog-and-epilog 。上述支持范围是此接口的明确子集，不提供通用 Windows 异常处理。
