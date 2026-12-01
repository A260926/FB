# 返回槽字节来源与调用上下文分析说明

本目录的 `return_slots.h` / `return_slots.cpp` 实现 `stackaudit::analyze`，
按 `analysis/contract.md` 对最多 4096 字节的 x86-64 机器码做**纯数据**静态
分析：只用随附的 HDE64 解码，不执行代码，也不把符号栈偏移转换成宿主指针。

## 1. 合成栈与两类“字节来源”

初始 RSP 是符号地址 `Stack(0)`，其余 GPR 为 Unknown。合成栈覆盖字节偏移
`[-256, 8)`（共 264 字节），根返回槽固定占 `[0,8)`，其 `call_pc` 取代码长度
（表示根之外的合成调用点）。

每个栈字节都带一个**来源标记**：

- `group == 0`：不携带可重建的栈指针。包括初始 Unknown 字节、CALL 槽里的
  返回偏移字节、以及立即数/Unknown 寄存器/窄写/单字节写等标量写入。
- `(group, pos)`：某一次**完整 8 字节 `Stack(offset)` 存储**产生的连贯指针
  组。同一组的 8 个字节分别记录 `pos = 0..7`（小端原位）以及该指针值
  `offset`。

寄存器只保存两种抽象值：`Unknown` 或 `Stack(offset)`。64 位寄存器到寄存器
的完整 MOV、以及精确的 64 位 load/POP，才会原样搬运 `Stack(offset)`；窄写
（8/16/32 位）把整个目标寄存器作废为 Unknown。

## 2. 返回槽字节在调用生命周期中的变化

1. **根槽建立**：根槽 `[0,8)` 是受保护活动槽，`dirty=0`；其 8 字节是合成
   返回地址（代码长度），标记为非指针来源（`group=0`）。因此对根槽做 64 位
   POP/load 只会得到 Unknown——返回偏移不是 `Stack` 别名。

2. **CALL 建槽**：`E8` 先要求 RSP 已知，令 `b = RSP - 8`。
   - `[b,b+8)` 必须完全落在 `[-256,8)`，否则该路径 Incomplete/OutOfRange；
   - 不得与任何** older active protected slot** 的区间相交，否则
     Corrupt/StackPivot（报告最顶层的相交旧槽）；
   - 子调用层数达到 `max_depth`（不含根，默认 8）则 Incomplete/Limit。
   通过后压入一个完整调用上下文帧 `{off=b, call_pc=CALL 指令 PC,
   ret_pc=CALL 后继 PC, dirty=0}`，RSP 变为 `Stack(b)`，并把 `[b,b+8)` 的
   字节标记**重置为 `group=0`**。这一步很关键：同一栈位置可能残留上一次
   调用留下的连贯指针组，新返回槽装入的是返回偏移，旧连贯性必须失效，不能
   被之后的别名 load 拼接复活。

3. **函数体内的普通写**：任何 store/PUSH（含写立即数、写 Unknown 值、写回
   相同数值的单字节）在写内存标签的同时，都会逐字节把所有与写入区间重叠的
   **活动**保护槽对应位 `dirty` 置 1。即使写入的数值与原字节相同，该字节
   来源也已失效。写一个连贯别名到别处时，目标 8 字节成为新的 `(group,pos)`
   组，同时照常标记重叠脏位。

4. **别名的完整保存与恢复**：
   - `mov [slot], rax`（RAX=`Stack(k)`，64 位）或 `push rax` 在目标处建立
     连贯组，8 字节共享同一 store 身份与原始位置；
   - 之后精确 64 位 `mov r, [slot]` / `pop r` 只有在 8 个字节仍全部属于同一
     `group` 且 `pos` 依次为 `0..7` 时，才恢复 `Stack(k)`；
   - 任何单字节覆盖、宽窄混写、跨组拼接都会破坏一致性，load 结果为 Unknown。
     若再把 Unknown 用作寻址基址，该路径以 Incomplete/Unsupported 终止，
     绝不会“凑”出一个指针。

5. **LEAVE**：等价于 `RSP = RBP` 后执行 POP RBP，使用同一套内存/连贯性规则；
   若 RBP 为 Unknown 导致 RSP 变 Unknown，后续取数按 Incomplete/
   Unsupported 处理。

6. **RET 消费**：`C3`/`C2 imm16` 先检查 `RSP == 栈顶活动槽 offset`，不等即
   Corrupt/StackPivot（优先级高于脏字节）；相等再检查该槽 `dirty`，任一脏位
   为 1 即 Corrupt/ReturnBytes，故障 PC 是该 RET，`call_pc/slot_offset`
   取栈顶帧。完好时弹出该帧（槽停止保护），RSP 变为 `off + 8 + 无符号 imm16`
   （C3 调整量为 0），并校验新 RSP 仍在 `[-256,8]`，否则 Incomplete/
   OutOfRange；非根 RET 只跳回**本调用自己的** `ret_pc`，根 RET 则让该路径
   成功结束。

7. **返回后的残留**：已弹出的槽不再受保护，但其字节标签和脏历史随内存保留
   直到被覆写；**子调用返回不会清除祖先槽的脏位**。因此“callee 先正常返回、
   调用者稍后执行根 RET 才读到坏返回槽”的路径不会漏报——祖先帧始终在
   `frames` 中，脏掩码跨返回保留。栈枢轴（如 `pop rax` 使 RSP=8 后 RET）
   则在 RET 的 RSP 比对处直接判 StackPivot。

## 3. 状态去重、路径选择与结论优先级

- 完整状态身份包含：PC、完整活动调用上下文（每一帧的 off/call_pc/ret_pc/
  dirty）、16 个寄存器的 `Stack(offset)|Unknown`、264 字节来源标签与活动
  指针组的 offset 表。
- 指针组身份在入集合前按栈地址扫描顺序**规范重编号**，所以循环里每次新建的
  store 身份不会让语义相同的状态被当成不同状态；真正改变寄存器偏移/内存/
  上下文的循环仍会产生新状态，直到 `max_states` 预算耗尽。
- 搜索按 witness（从入口到当前指令起始 PC 的偏移序列）的
  `(指令数, 字典序)` 优先级展开并去重。第一个被证明的最短 corruption 即
  全局最优：同层按字典序，且所有子路径只会更长。报告的 `witness` 包含入口
  与故障指令，例如六字节样例 `c6 44 24 07 00 c3` 得到
  `status=Corrupt fault_pc=5 call_pc=6 slot_offset=0 witness=0,5`。
- 若没有 corruption，但存在任何未决端点（解码/截断/内部目标冲突、不支持
  编码或寻址、栈外访问、深度或状态预算），返回 Incomplete 并按同一顺序给出
  最早未决端点的 witness；只有所有可达路径都以完好根 RET 或同状态循环收尾
  时才返回 Safe。参数非法（空/超长代码、入口越界、选项越界、空指针等）返回
  Invalid/None、`states=0`、空 witness。
- `analyze` 无任何可变全局状态，不保存代码指针，Report 自持 witness 存储；
  同一输入可反复分析，输入字节不会被修改。

## 4. 构建与验证

- `bash task_support/build.sh` 会编译 `src/hde/hde64.c`，并自动把
  `analysis/*.cpp`（即 `analysis/return_slots.cpp`）编入
  `.task-build/libstackaudit.a`。
- `bash task_support/run.sh target` 依次链接并运行：
  `task_support/api_probe.cpp`（正常根 RET 的消费者检查）、
  `task_support/driver.c + tests/return_slots.cpp`（aliases/returns/search
  三组共 27 个用例）、`examples/return_slots.cpp` 对六字节样例的输出校验，
  最后运行原 `baseline/decode.c` 解码基线。
- 命令行用法：

  ```sh
  c++ -std=c++17 -I. examples/return_slots.cpp .task-build/libstackaudit.a \
      -o .task-build/example
  .task-build/example path/to/code.bin
  # RETURN_DEMO status=Corrupt fault_pc=5 call_pc=6 slot_offset=0 witness=0,5
  ```
