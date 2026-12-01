# ZydisSecretFlow — 离线秘密来源分析

`include/Zydis/SecretFlow.h` 公开 `ZydisSecretFlowAnalyze` / `ZydisSecretFlowFree`，
实现在 `src/SecretControl.c`（解码、CFG 校验、后支配与控制依赖）和
`src/SecretFlow.c`（字节/flag 标签传递、联合不动点、报告组装）。它**只解码、
不执行**任何机器码，复用 Zydis 的解码结果、寄存器枚举/归一化与
`cpu_flags` 读写掩码。

## 分析模型（与 task_support/contract.md 一致）

- 每个来源是一个 64 位集合：第 `k` 位表示调用者赋予的秘密编号 `k`，`0` 表示公开。
- GPR 状态为 `gpr[16][8]`，顺序 RAX,RCX,RDX,RBX,RSP,RBP,RSI,RDI,R8…R15；
  每寄存器 8 个字节 lane，字节 0 为最低位。flags 顺序 CF,PF,AF,ZF,SF,OF。
- 入口 GPR/flags 来自 `ZydisSecretRequest`（入口 flags 全部视为已定义）；
  其余块只能经可达前驱传播到达；合流按字节/flag 取并集，单调不动点。
- 控制依赖采用合同给定的后支配边游走算法；块控制标签是控制它的 Jcc 分支标签
  并集；分支标签 = 该指令实际 `tested` 的 flags 标签 ∪ 所在块 control。
- 控制影响在后支配点结束（普通菱形汇合块 control 回 0），但分支内写出的
  GPR/flags 字节按规则并入 control，值标签会随传播在汇合后保留。
- 循环与不可约图通过工作list 单调迭代到稳定；块编号与后继数组顺序不影响
  按 offset 排序后的规范报告（测试中有重排/反序边等价性用例）。
- 输出 `states` 为每条可达指令**之前**的状态，按 offset 排序；`events` 只保留
  非零标签，按 `(offset, kind)` 排序并对同键取并集。

## 支持的指令与形态

- 模式：64 位 long mode，普通 legacy/REX 编码（拒绝 VEX/EVEX/XOP/MVEX/REX2）。
- GPR：RAX…R15 及其 8/16/32 位别名（含 AH/CH/DH/BH 与 SPL/BPL/SIL/DIL、
  R8B…R15B）；32 位写零扩展高 4 字节，高 4 字节仍并入该指令 control。
- 指令：`MOV`（寄存器/立即数/单个内存操作数，含 load 与 store）、
  `MOVZX`、`MOVSX`、`MOVSXD`、`LEA`（普通 64 位 base/index 寻址，不算访存）、
  `ADD/SUB/AND/OR/XOR/CMP/TEST`（寄存器/立即数）、寄存器 `CMOVcc`、
  寄存器 `SETcc`、`NOP`、直接 `JMP`、16 个条件 `Jcc`、`RET`。
- 寻址：base/index 为 64 位 GPR 或 RIP（RIP 与位移视为公开）；scale 1/2/4/8。
- 前缀：允许操作数大小前缀 `0x66` 与 REX；拒绝 LOCK(`F0`)、REP/REPNE(`F2/F3`)、
  任何段超越（`26/2E/36/3E/64/65`，显式拒绝 FS/GS）与地址大小覆盖 `67`
  （`address_width != 64`）。
- 拒绝：`CALL`、间接转移（寄存器/内存目标的 JMP）、`PUSH/POP`、
  `LOOP/LOOPcc/JCXZ/JRCXZ`、向量指令、以及上述范围外的一切指令——
  遇到即返回 `ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED` 与指令 offset，
  不会把目的简单清成公开。

## 来源标注与事件

- 每个 MOV load 的返回值由 `ZydisSecretLoad`（按指令 offset）逐字节指定；
  未列出的 load 各字节公开。load 表必须：offset 唯一、指向真正的 MOV load、
  `labels[width..7]` 全零；否则参数错误并给出该 offset。
- 地址事件标签 = base/index 实际使用字节并集 ∪ control（RIP/位移公开）：
  - `ZYDIS_SECRET_LOAD_ADDRESS`：MOV load 的有效地址非零；
  - `ZYDIS_SECRET_STORE_ADDRESS`：MOV store 的有效地址非零；
  - `ZYDIS_SECRET_BRANCH`：Jcc 实际读取的条件 flags ∪ control 非零。
- 地址标签不会加入 load 返回值；内存不建立写后读模型，store 不更新 load 表；
  分析者应为所有 load 独立标注来源。

## 错误与报告所有权

- 状态码（`include/Zydis/SecretFlow.h`）：
  - `ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST`（参数/load 表；无法定位时
    `error_offset = (ZyanUSize)-1`）；
  - `ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH`（块范围/重叠、后继越界或与编码
    目标不一致、块中提前控制转移、目标无块、可达闭环到不了 RET）；
  - `ZYDIS_SECRET_FLOW_STATUS_DECODE`（截断/非法编码）；
  - `ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED`（范围外指令/形态、读取未定义 flag）；
  - `ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY`。
- 失败时报告不发布任何 `states/events`（指针为空、计数为 0），仅设置
  `error_offset`；请求输入从不被修改。成功报告拥有自己的数组，用
  `ZydisSecretFlowFree` 释放；零初始化/已释放报告可安全重复 Free。

## 保守分析边界（不做什么）

1. **不执行代码、不做具体值/路径分析**：不做常量条件剪枝，Jcc 两边都视为可达；
   即使两臂写出完全相同的常量，控制依赖仍按保守规则保留（合同短例）。
2. **不建模内存**：没有内存写后读、没有栈/RET 隐式读取、不模拟
   PUSH/POP/CALL 对 RSP 与内存的影响；所有 load 来源由调用者标注。
3. **字节级合并是保守的**：算术结果按对应字节合并输入标签；flags 的数据来源
   取所有输入字节并集；LEA/CMOV 的每个结果字节并入 base/index 或旧目的+源+
   条件 flags 的并集，可能过报告（假阳性），不会因模型过粗而漏报合同规定的
   隐式流。
4. **控制依赖是语法后支配近似**：循环头可能出现自控制依赖（合同给定边游走
   算法的直接结果），并通过不动点与数据标签联合收敛；不做路径可行性证明。
5. **未定义 flag 显式失败**：例如逻辑运算后 AF 变为未定义；若可达指令实际
   读取未定义的受跟踪 flag，返回 UNSUPPORTED 而不是把它当公开。当前支持的
   Jcc/CMOVcc/SETcc 条件只读取 CF/PF/ZF/SF/OF。
6. **仅覆盖列出的指令与 64 位 legacy/REX 子集**；遇到其他指令一律拒绝，
   不提供“清空目的标签”式的降级。
7. 标签位只有 64 个秘密编号；集合增长是单调并集，不动点必然终止。

## 验证

- `bash task_support/run.sh baseline`：原始 Zydis 解码对照。
- `bash task_support/run.sh target`：重建生产库，编译运行
  `task_support/driver.c tests/secret_flow_cases.c`（control/lanes/sinks
  三组共 23 个 task_case、545 项 TASK_CHECK）、`task_support/api_smoke.c`、
  `examples/secret_flow.c`（打印 `SECRET_FLOW_DEMO_OK`），最后再跑解码对照。
