# RTM 写入路径静态复核（libudis86/rtm）

本目录说明 `libudis86/rtm.h` 提供的只读 RTM（Restricted Transactional
Memory）分析器，以及为支持它而补齐的 x86-64 RTM 指令解码。所有分析都只
解释调用方提供的本地合成字节，**不执行任何机器码**，也不根据反汇编文本
反推语义；语义全部来自 `ud_disassemble()` 产出的结构化指令与操作数。

构建与验收：

```sh
bash task_support/run.sh baseline   # 旧功能与解码对照（不含 rtm.c）
bash task_support/run.sh target      # 构建生产库 + 固定 API 消费者 +
                                     # tests/rtm_cases.c 四组用例 +
                                     # examples/rtm_audit.c 与 demo 核对
```

`task_support/run.sh target` 直接把新增的 `libudis86/rtm.c` 链入
`.task-build/libudis.a`，编译 `task_support/driver.c tests/rtm_cases.c`
（测试通过 `task_support/check.h` 的 `task_cases/task_case_count` 注册
`decode / rollback / visibility / limits` 四组），运行固定 API 消费者
`task_support/api_consumer.c`、示例 `examples/rtm_audit.c` 并 `cmp`
`task_support/demo.expected`，最后运行常规解码对照 `task_support/baseline.c`
与 udis86 自带 `tests/libcheck.c`。核心、测试、示例均为 C99 + 标准库。

---

## 1. 解码器补齐（沿现有 ud_disassemble / 结构化操作数 / Intel·AT&T 输出）

三条 RTM 指令使用与真实 x86-64 汇编器一致的编码（已用独立的 x86-64
汇编/反汇编器交叉确认）：

| 指令 | 编码 | 表内接线 | 结构化操作数 |
| --- | --- | --- | --- |
| `XBEGIN rel32` | `C7 F8 <rel32>` | 主表 `0xC7 → ud_itab__412`（`UD_TAB__OPC_REG`，reg 字段索引 7）的第 7 槽 → 新 `ud_itab` 条目 1761 | `OP_J / SZ_Z` → `UD_OP_JIMM`，`size=32`，`lval.sdword` 为有符号 rel32；长度 6 |
| `XEND` | `0F 01 D5` | `0F → ud_itab__17[0x01] → ud_itab__117`（`OPC_MOD`，mod=3 取索引 1）`→ ud_itab__118`（`OPC_REG`，reg=2）`→ ud_itab__136`（`OPC_RM`，rm=5）第 5 槽 → 条目 1762 | 无操作数；长度 3 |
| `XABORT imm8` | `C6 F8 <imm8>` | 主表 `0xC6 → ud_itab__411`（`OPC_REG`，reg=7）第 7 槽 → 条目 1763 | `OP_I / SZ_B` → `UD_OP_IMM`，`size=8`，`lval.ubyte` 为立即数字节；长度 3 |

改动只在 `libudis86/itab.h`（枚举尾部追加
`UD_Ixbegin / UD_Ixend / UD_Ixabort`，位于 `UD_Ipause` 之后、
`UD_MAX_MNEMONIC_CODE` 之前）、`libudis86/itab.c`
（`ud_mnemonics_str[]` 尾部追加 `"xbegin"/"xend"/"xabort"`；
`ud_itab[]` 尾部追加 1761–1763 三个条目；把三个原来为 `INVALID` 的
组表槽位改指向新条目）。没有移动任何既有枚举值或表项，没有改动
`struct ud`（`ud_t`）布局与任何旧接口，旧解码接口与 ABI 保持不变；
Intel 与 AT&T 翻译器是通用操作数打印，因此无需特判即输出
`xbegin 0x<target>` / `xend` / `xabort 0x2a` 与
`xbegin 0x<target>` / `xend` / `xabort $0x2a`。

相对目标按 udis86 的约定计算：`target_offset = pc_offset + insn_len +
sign_extend(rel)`（rel8 取 `int8`，rel32 取 `int32`）。

---

## 2. 公共接口（`libudis86/rtm.h`）

```c
struct ud_rtm_cell { uint64_t address, value; };
struct ud_rtm_input {
    const uint8_t *code; size_t size, entry; uint64_t base, gpr[16];
    const struct ud_rtm_cell *cells; size_t cell_count;
    size_t max_states; unsigned max_depth;
};
struct ud_rtm_terminal { size_t pc; uint64_t gpr[16], memory[16];
                         size_t *trace, trace_count; };
struct ud_rtm_event { size_t pc; enum ud_rtm_event_kind kind; unsigned depth;
                      uint64_t committed_before[16], tentative_before[16],
                               committed_after[16];
                      size_t *trace, trace_count; };
struct ud_rtm_diagnostic { size_t pc; enum ud_rtm_reason reason; };
struct ud_rtm_report { int complete;
                       struct ud_rtm_terminal *terminals; size_t terminal_count;
                       struct ud_rtm_event *events; size_t event_count;
                       struct ud_rtm_diagnostic *diagnostics; size_t diagnostic_count; };
int  ud_rtm_analyze(const struct ud_rtm_input *, struct ud_rtm_report **out);
void ud_rtm_free(struct ud_rtm_report *);
```

约定：

- 所有 `pc`、`trace` 位置都是**代码缓冲偏移**，不是虚拟地址；`base`
  只用于 RIP 相对寻址的虚拟有效地址计算（`EA = base + (pc + len) + disp`）。
- GPR 顺序固定为
  `RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8..R15`
  （即 udis86 `UD_R_RAX + 0..15`，与头文件注释一致）。
- `terminal.memory[i]` / 事件的三个内存快照数组按**输入 cell 顺序**排列；
  不足 16 个的尾部清零。分析器绝不通过 `const` 输入指针改写调用方的
  `cells[].value`（用例中有对 `cell.value` 不变的断言）。
- `ud_rtm_analyze` 对合法输入始终返回 0 并给出报告（包含部分路径结果与
  诊断）；仅当参数非法（`in/out` 为 NULL、`code==NULL`、
  `cell_count>16`、`max_states==0`、`cell_count>0 但 cells==NULL`）或
  内存分配失败时返回非零，且不写 `*out`（调用方传入的 `*out` 保持
  NULL）。报告拥有其中所有数组与 `trace` 的所有权；`ud_rtm_free(NULL)`
  安全。

---

## 3. 探索模型与状态关联

探索是一个确定性的广度优先工作列表（FIFO），每个内部状态 `RtmState`
携带：当前 `pc`、16 个 GPR、已提交内存 `committed[16]`、暂存覆盖
`tent[16]` 与脏标记 `dirty[16]`、事务深度 `depth`、最外层检查点
（`fb_pc`、`ck_gpr[16]`、`ck_mem[16]`）以及该路径自己的 `trace`。

- **检查点只属于最外层 XBEGIN**。每次最外层 XBEGIN（在 `depth==0`
  处执行）都：
  1. 快照当前 16 个 GPR 与已提交 cell 内存；
  2. 产生一条**立即中止到 fallback** 的路径：目标为该 XBEGIN 的 rel32
     目标，`RAX=0`（按 x86 语义零扩展，即整个 `gpr[0]=0`），其余 GPR
     保持检查点，深度回到 0；该派生不产生 `UD_RTM_ABORT` 事件
     （事件只记录显式 `XABORT` 与最外层 `XEND` 提交）；
  3. 产生成功路径：`depth=1`，继续执行 XBEGIN 之后的指令。
- **内层 XBEGIN**（`depth>0`）只把深度加一，不替换检查点、不新增
  fallback；所有中止都回到最外层 XBEGIN 的 fallback。
- **内层 XEND**（`depth>1`）只把深度减一，不发布任何写入、不产生事件。
- **最外层 XEND**（`depth==1`）把暂存集合发布到已提交内存，产生
  `UD_RTM_COMMIT` 事件（含前后快照与路径 trace），深度归零。
- **XABORT**：
  - 在事务外（`depth==0`）按无操作继续（执行下一条指令）；
  - 在事务内：先产生 `UD_RTM_ABORT` 事件；丢弃整个暂存集
    （`dirty` 清零、内存视图恢复为最外层检查点 `ck_mem`）；恢复最外层
    GPR 检查点 `ck_gpr`；然后用零扩展的
    `((imm8 << 24) | 1 | (depth > 1 ? 32 : 0))` 覆盖 `RAX`
    （32 位运算后写入 `uint64_t`，高位为零）；深度归零并转到最外层
    fallback。不模拟中断、缓存冲突等自发中止。
- **内存读取**先看本事务的暂存写（`dirty[i] ? tent[i] : committed[i]`）；
  **事务内写入**只改暂存层；**事务外普通写**直接更新已提交内存并立即可见。
- 内存只支持无段前缀的 RIP 相对 8 字节 MOV：有效地址做 64 位不回绕检查
  （回绕记 `UD_RTM_MEMORY`），且必须**恰好命中一个**输入 cell
  （地址严格等于某个 `cell.address`；命中 0 个或多个、落到单元中间的
  部分访问都记 `UD_RTM_MEMORY`）。带 `FS/GS`（以及任何）段覆盖的 MOV
  记 `UD_RTM_UNSUPPORTED` 并停止该路径，不猜测段基址；无段前缀的正常
  RIP 读写照常。
- 支持的指令子集严格为：`NOP`（含 udis86 把 `90`/`xchg rax,rax`
  归并成的 NOP）、`RET`（`C3`）、直接 `JMP`（`EB/E9` 的 `UD_OP_JIMM`
  形态；间接跳转不在子集）、全部条件 `Jcc`（`70–7F` 与 `0F 80–8F` 及
  `jcxz/jecxz/jrcxz` 的 JIMM 形态）、64 位 MOV
  （`48 B8+rd imm64` 的寄存器←立即数；`48 C7 /0 mod=3 imm32` 的
  寄存器←符号扩展立即数；`48 89/8B /r` 的 64 位寄存器↔寄存器；
  `48 C7 05` 的 RIP 相对立即数八字节写；`48 89 05` 的 RIP 相对寄存器
  八字节写；`48 8B 05` 的 RIP 相对八字节读），以及三条 RTM 指令。
  `Jcc` 两侧都探索且不推断标志；`LOOP/LOOPNE` 等带隐式计数语义的指令
  与任何其他成功解码但不在子集内的指令（如 `UD2 = 0F 0B`）一样记
  `UD_RTM_UNSUPPORTED`。

### 循环合并与状态上限

- 入队前计算完整语义键（`pc, depth, fb_pc, gpr[16], committed[16],
  tent[16], ck_gpr[16], ck_mem[16], dirty[16]`，**不含 trace**）。
  键完全相同的后继视为同一内部状态，不再入队（用于回边终止循环）；
  同一 `pc` 但检查点/寄存器/内存不同的状态键不同，绝不会合并，因此
  “两条路径同 PC 却有不同检查点”的寄存器与内存始终各自关联、不取并集。
- `max_states` 是入队的不同内部状态数上限（根状态计 1）。当某个新状态
  因预算被拒（且不是重复合并）时，在当前指令位置追加一条
  `UD_RTM_LIMIT` 诊断；已入队的状态继续处理完，已得到的终态与事件
  全部保留。预算用尽不会被伪装成完整结果。
- `max_depth` 是允许进入的最大事务深度；执行某 XBEGIN 会使深度变为
  `depth+1` 且 `depth+1 > max_depth` 时，在该 XBEGIN 偏移记
  `UD_RTM_DEPTH` 并停止该路径。

### 路径停止与诊断归属

每条路径遇到下列情况即停止并记录诊断，其他工作列表路径继续：

| reason | 数值 | 含义 | `diagnostic.pc` 归属 |
| --- | --- | --- | --- |
| `UD_RTM_DECODE` | 1 | 指令非法/截断，或 udis86 给出 `UD_Iinvalid`（含窗口字节不足） | 尝试解码的指令起始偏移 |
| `UD_RTM_UNSUPPORTED` | 2 | 解码成功但不在支持子集（其他指令、非 RIP 内存 MOV、带段覆盖的 MOV、非 64 位 MOV 形态等） | 该指令起始偏移（FS/GS 前缀指令记前缀所在的指令首字节） |
| `UD_RTM_TARGET` | 3 | 直接 JMP/Jcc/XBEGIN fallback/XABORT 转移目标超出代码缓冲（或地址算术失败）；条件分支的坏一侧停止，好一侧继续 | 执行转移的那条指令的偏移；根 `entry` 越界时为 `entry` |
| `UD_RTM_MEMORY` | 4 | RIP 有效地址发生 64 位回绕，或未恰好命中一个八字节 cell（含部分访问） | 该 MOV 指令起始偏移 |
| `UD_RTM_CONTEXT` | 5 | 事务外执行 `XEND`，或活动事务中执行 `RET` | 该指令起始偏移 |
| `UD_RTM_DEPTH` | 6 | XBEGIN 会超过调用者指定的 `max_depth` | 该 XBEGIN 起始偏移 |
| `UD_RTM_LIMIT` | 7 | 新增内部状态超过 `max_states` 预算 | 触发扩展的当前指令偏移 |

**只要诊断数组非空（任意 reason，包括 LIMIT），`report.complete` 即为
0**；`complete=1` 当且仅当没有任何诊断且没有截断。报告仍保留其他路径
的终态与事件。

---

## 4. 结果顺序、事件类型与去重

- **终态 `terminals`**：每个在 `depth==0` 到达的 `RET` 产生一个终态，
  含该路径完整 16 个 GPR、按输入顺序的 cell 内存与完整实际指令
  `trace`（trace 记录沿该路径实际执行的每条指令的缓冲偏移，包含
  XBEGIN/XEND/XABORT 与最终 RET；事件的 trace 截止到该事件指令）。
  终态按
  `(pc, gpr[0], gpr[1], …, gpr[15], memory[0], …, memory[15])`
  升序排序（数值比较）。观测内容（`pc + 全部 GPR + 全部 memory`）完全
  相同的终态只保留第一条探索路径的 trace（同内容终态去重）；不同
  检查点导致的不同 GPR/内存组合不会被去重。
- **事件 `events`**：按探索中发生的先后（BFS 处理顺序）追加，不排序。
  - `UD_RTM_COMMIT = 1`：仅最外层 XEND。`depth` 为提交时深度（=1）；
    `committed_before` 为发布前已提交 cell 镜像，
    `tentative_before` 为事务内可见的暂存镜像（未写 cell 取已提交值），
    `committed_after` 为发布后的镜像（脏 cell 取暂存值）。
  - `UD_RTM_ABORT = 2`：仅显式 XABORT（事务内）。`depth` 为中止时
    深度（嵌套时 >1，状态字据此置 `0x20`）；
    `committed_before` 为中止前已提交镜像，`tentative_before` 为被丢弃
    的暂存镜像，`committed_after` 为恢复后的最外层检查点内存。
  - 每次事件都带该路径截至事件指令的 `trace` 副本。XBEGIN 产生的
    立即 fallback 分叉不是事件。
- **诊断 `diagnostics`**：按路径遇到的先后追加，不排序；不同路径在同一
  偏移各记一条是允许的（各自代表一条停止路径）。

示例 `examples/rtm_audit.c` 在此基础上对打印行再按
`(pc-offset, RAX=gpr[0], cell=memory[0])` 排序输出（与本文件第 5 节
格式一致）。

---

## 5. 命令行示例 `examples/rtm_audit.c`

用法恰好两个参数：

```sh
cc -std=c99 -I. examples/rtm_audit.c .task-build/libudis.a -o rtm_audit
rtm_audit task_support/demo.bin out.txt
```

固定审计配置（见 `task_support/rtm-demo.md`）：`base=0x1000`、
`entry=0`、16 个 GPR 全零、单个 cell `{address=0x2001, value=3}`、
`max_states=4096`、`max_depth=8`。

输出为 UTF-8 文本、十进制数：

```
COMPLETE <0|1>
TERM <pc-offset> <RAX> <cell-value>
...
```

`task_support/demo.bin` 是 `90 C3`（NOP; RET @1），所以
`task_support/demo.expected` 为：

```
COMPLETE 1
TERM 1 0 3
```

退出码：分析器返回非零或文件读写错误 → 非零；报告 `complete=0`
（含任何诊断或截断）→ 写完文本后退出 `2`；成功且完整 → `0`。

---

## 6. 测试覆盖（`tests/rtm_cases.c`）

`tests/rtm_cases.c` 注册 18 个用例，由 `task_support/driver.c` 按
四组统计，每组至少一个用例、每个用例至少一条 `TASK_CHECK`：

- **decode（5 例，90 项检查）**：三条 RTM 指令的助记符/操作数/
  Intel·AT&T 文本与负 rel32；普通/FS/GS 三种 RIP 读取对照
  （`48 8B 05 …` 命中 `0x3007`；`64/65` 前缀记 UNSUPPORTED@0）；
  `74 01 C3 0F 0B` 的 RET@2 终态与 UD2@3 诊断共存且 complete=false；
  截断指令与 `0F 0A` 非法码记 DECODE；参数校验与 `Free(NULL)`；
  单个 `ud_t` 跨 RTM/普通 MOV/RET/UD2 缓冲复用。
- **rollback（4 例，62 项检查）**：嵌套（depth=2）XABORT imm7 的
  状态字 `0x07000021`、恢复 `RCX=0xBBBB/RBX=0xCCCC` 后在 fallback
  用恢复的 RBX 继续写 cell=`0xCCCC`、两条终态与 ABORT 快照/trace；
  base `0x4000`/cell `0x4200` 的 imm `0x55` 回滚前后快照
  （`DEADBEEF → 0x42 → DEADBEEF`，状态 `0x55000001`）；事务外
  XABORT 无操作；失败报告释放后同一库复跑成功用例。
- **visibility（5 例，94 项检查）**：最外层 XEND 提交后读到 7、
  COMMIT 快照 `100/7/7`，立即 fallback 路径保留旧值 100；内层 XEND
  不提交（仅 pc44 一个 COMMIT，pc34 无事件）；同一 cell 覆写两次后
  的暂存读顺序（RAX=0x11、RCX=0x22）与提交后 RDX=0x22；
  `74 10` 分叉到两个 XBEGIN、共享 RET@37 的四条终态与两个 ABORT 事件
  （`0x1111`/`0x2222` 检查点严格关联，状态字 `0x11000001`/
  `0x22000001`）；imm32 负数符号扩展（`-1 → 0xFFFF…FFFF`）与普通写
  立即可见。
- **limits（4 例，60 项检查）**：MOV+回边 Jcc 与自循环的状态合并
  终止及 trace；`max_states=2/1/64` 的 LIMIT 计数与保留终态；
  `max_depth=1` 的 DEPTH@6 与 `max_depth=8` 下活动事务 RET 的
  CONTEXT@12；Jcc/JMP 目标越界的 TARGET（好侧保留）、cell 未命中/
  部分访问的 MEMORY、64 位地址回绕的 MEMORY。

所有预期偏移与数值都在测试中以字面量独立写出，并经独立汇编器/
反汇编器与探针核对。
