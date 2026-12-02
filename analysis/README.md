# bank_cfg — 银行切换 6502 固件的静态可达性分析

`analysis/bank_cfg.h` / `analysis/bank_cfg.cpp` 在随附的单指令反汇编器
（`util/m6502dasm.h`）之上实现一个 C++17 静态分析模块，用于回答：
给定固定 16 KiB ROM、1/2/4/8/16 个各 16 KiB 的银行镜像、一个位于
`$C000–$FFFF` 的入口、初始银行和可选的 256 个零页已知字节，从入口
**可能**执行到哪些位置、经过哪些控制流边、在哪些点无法继续判定。

它是保守的可能可达图（may-analysis），不是路径敏感证明；但不会把
已知常量、已知分支或银行差异一律抹成未知：

- 每个分析位置是 `(当前银行, 逻辑 PC, 完整返回地址栈)`；同一逻辑地址在
  不同银行或不同返回上下文下是不同节点。根入口返回栈为空，不占用
  调用者设置的返回栈深度（1..8）。
- 每个节点保存 A/X/Y、N/Z/C 和 256 个零页字节的抽象入口状态；每个单元
  只有“单一常量”或“未知”。多个前驱汇合时，只有常量完全相同才保留常量，
  否则变未知；状态变化会通过工作列表重新传播，直到单调汇合稳定。
- 立即数和镜像中的指令/数据字节是已知常量；`$8000–$BFFF` 按当前银行
  取字节，`$C000–$FFFF` 按固定 ROM 取字节；零页（含绝对寻址落到
  `$0000–$00FF` 时）使用零页摘要；其余 RAM/IO 读取（含 `$5FF1`）未知。
- 写 `$5FF0`：写入值已知时只产生 `value & (银行数−1)` 一个银行的切换边；
  未知时向全部银行各产生一条银行切换边。切换后下一条指令起按新映射取码。
- 条件分支：标志已知时只走成立或不成立一侧；标志未知时两侧都建边。
  分支后不做额外寄存器关系推理。
- `JSR` 记录压入的顺序后继地址并把它放入返回栈，不补“忽略子程序效果”的
  续接边；`RTS` 只连到栈顶，弹栈后沿用 **RTS 执行时的银行**（子程序可能
  已换银行）以及被调用者留下的寄存器/标志/零页。空栈 RTS、超过深度限制、
  `JMP ($nnnn)` 指针字节未知（保留 NMOS 页内回绕，如 `$02FF` 高字节取
  `$0200`）、转移目标落在 RAM、编码字节缺失、显式写硬件栈页
  `$0100–$01FF`、遇到子集外操作码、达到 `max_positions`，都会登记带位置
  和原因的未决项并停止该路径（局部未知不影响其他路径）。
- `BRK` 是本分析范围的正常终止点，不展开中断，不产生未决项。

## `complete` 与未决项（issues）的含义

`AnalyzeResult::complete` 为真当且仅当 `issues` 为空，即图中所有被探索的
路径都在支持的指令上到达正常终止（如 `BRK`）或循环稳定收敛，没有任何
无法静态闭合的点。

只要出现下列任一情况，`complete` 即为假，并且 `issues` 中给出
`kind / bank / pc / opcode / reason`（节点、边、未决项均按稳定顺序排序）：

| issue kind | 含义 |
|---|---|
| `unsupported_opcode` | 遇到支持子集之外的合法/非法操作码，该路径停止 |
| `unsupported_stack_write` | STA/STX/STY 绝对寻址显式写 `$0100–$01FF`，可能覆盖真实返回槽，停在写入处 |
| `unresolved_indirect` | `JMP ()` 的指针两个字节中有未知值；不扫描地址猜目标 |
| `jump_to_ram` | JMP/JSR/条件分支的目标落在无镜像的 RAM/IO 区（`$0000–$7FFF`） |
| `missing_encoding` | 一条指令的编码字节不能全部由镜像映射提供（含 16 位 PC 回绕到 RAM） |
| `empty_stack_return` | 根上下文之外的 `RTS` 遇到空返回栈 |
| `return_depth_limit` | JSR 会使返回栈深度超过调用者设定的 1..8 |
| `position_limit` | 不同分析位置数达到 `Options::max_positions`，图被截断 |
| `bad_config` | 镜像大小/银行数、入口、初始银行或深度参数非法 |

注意：未知 RAM 读取、未知比较标志导致的双侧分支、未知银行值扇出到全部
银行，本身是**正常的保守建模**，不会产生 issue，也不会使 `complete`
变假；它们让图包含更多可能边和更宽的抽象状态。只有“分析规则无法继续
闭合某条路径”的情况才进 issues 并把整份结果标为不完整。

## 程序接口

```cpp
#include "analysis/bank_cfg.h"

bankcfg::MemoryImage image;          // fixed: 16384 bytes; banks: 1/2/4/8/16 x 16384
image.fixed = ...;                   // 从原始镜像文件读入
image.banks.push_back(...);          // 按银行顺序

bankcfg::Options opt;
opt.entry = 0xC000;                  // 必须在 $C000-$FFFF
opt.initial_bank = 0;
opt.max_return_depth = 8;             // 1..8
opt.max_positions = 200000;
// opt.zp.known[i] / opt.zp.values[i] 传入逐字节零页已知标记；默认全未知

bankcfg::AnalyzeResult result = bankcfg::analyzeBankCfg(image, opt);
// result.complete / result.nodes / result.edges / result.issues
// result.findNode(bank, pc, return_stack)
```

结果独立持有全部数据（节点中的实际编码字节及每个字节来自固定镜像还是
哪个银行文件的偏移、最终抽象状态、根路径边序列），不借用输入镜像。
分析器只使用结构化反汇编入口 `m6502dasm_decode()`，不调用
`m6502_tick`，也不重新解析反汇编文本。

`util/m6502dasm.h` 新增的结构化入口：

```c
m6502dasm_status_t m6502dasm_decode(
    uint16_t pc,
    m6502dasm_fetch_fn fetch_cb,   /* 返回 0 成功并填字节；非 0 = 字节不足 */
    void* user_data,
    m6502dasm_insn_t* out);        /* 调用者持有 */
```

结果含 `opcode / length / mode / indirect / bytes[3] / rel / operand /
name`。长度与模式直接取自原有 `_m6502dasm_ops[cc][bbb][aaa]` 寻址表，
取字节顺序与文本入口完全一致；文本 `m6502dasm_op()` 现在只是该共享解码
核心的格式化前端，因此没有复制第二份 256 项长度表，旧的（含未公开
指令）文本反汇编行为保持不变。

## 构建与测试

```bash
bash task_support/run.sh baseline   # 原反汇编与 m6502_tick 写出 45 的基线
bash task_support/run.sh target     # 编译并运行 tests/bank_cfg_cases.cpp
                                    # （decode/banks/returns/fixedpoint/incomplete
                                    #  五组），再编译运行 examples/bank_cfg.cpp
```

示例用法（最后两个参数固定为入口和初始银行，中间全部是银行镜像列表）：

```bash
./build/bank_cfg_demo build/demo-fixed.bin build/demo-bank0.bin 0xC000 0
# 多个银行：
./build/bank_cfg_demo fixed.bin bank0.bin bank1.bin 0xC000 0
```

示例打印每个节点（银行、PC、返回栈、助记符、实际字节与来源偏移、最终
抽象入口状态、根路径）、每条边（顺序/jump/条件两侧/调用/返回/银行切换
及附加地址）和每条未决原因，最后输出
`BANK_CFG_DEMO complete=<0|1> nodes=<n> edges=<e>`。
