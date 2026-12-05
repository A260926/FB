# 实现说明

## 内核结构（src/core.js）

纯 JavaScript、无第三方依赖。所有机器状态（架构寄存器、重命名表、ROB、保留站、译码队列、
挂起异常、提交历史）都是普通可序列化数据，因此每个周期快照可以直接 JSON 保存。

### 周期阶段

每周期按 取指/译码 → 提交 → 执行 → 发射 的顺序推进：

1. `_fetchStage`：按 `issueWidth` 取指，最多填满 `fetchQueueSize` 的译码队列。
2. `_commitStage`：只允许 `rob[0]` 提交，每周期最多 `commitWidth` 条。队首未完成时记录
   `head-not-done`（ROB 满时 `head-not-done-rob-full`）停顿。
3. `_executeStage`：
   - 对所有 `pending` 且操作数全部就绪的保留站项，置 `busy`、写入固定延迟；
   - 对所有 `busy` 项减一，归零即 `_completeEntry`：结果写入 ROB、`done`，并
     `_wakeConsumers` 按标签唤醒消费者。
4. `_issueStage`：检查 ROB 与保留站空位，从译码队列取出、分配递增标签 `nextTag`、
   解析操作数（就绪值或生产者标签）、写入重命名表、占用保留站。

执行完成当周期不会提交：完成发生在阶段 3，下一次提交最早在下个周期的阶段 2。

### 重命名与唤醒

- `trueRegs[reg]` 是 `{kind:'arch', value}` 或 `{kind:'rob', tag}`。
- 发射写指令时立即把映射改成自己的标签，因此后续读者记录该标签。
- `_wakeConsumers(writerTag, value)` 只遍历 `ref.tag === writerTag` 的等待项。
  旧写者写回时不会唤醒等待新标签的消费者。
- 提交写指令时：若 `trueRegs[dest]` 仍指向自己，恢复为 `arch`；
  否则保留新映射，并发出 `rename-preserved` 事件，说明“旧结果未覆盖新映射”。

### 精确异常

- `_completeEntry` 遇 TRAP 只置 `trapArmed=true`、状态“完成·异常挂起”，并发出
  `trap-armed` 事件；`report` 仍为 `pending`。
- `_commitEntry` 处理队首 TRAP 时 `_raiseFault`：记录 `fault`（标签/指令序号/PC/周期/
  此前已提交序号），发出 `trap-reported`、`halt` 事件，`_flushYounger` 清空其后投机指令，
  PC 停在该 TRAP 自身的地址，`halted=true`。
- 分支在 `_commitEntry` 才判定：`taken && targetIndex !== index+1` 时
  `branchMispredicts+=1`，`_flushYounger` 丢弃全部年轻 ROB 项、清空保留站与译码队列、
  把映射全部恢复为 `arch`，取指重定向到目标；`discardedArmedTraps` 从时间线汇总。
- 若更老分支判错，年轻且已 `trapArmed` 的 TRAP 属于“全部年轻 ROB 项”，因此被丢弃，
  永远不会 `_raiseFault`。

### 换段（暂停后改下一段程序）

`replaceProgram(source, reason, { keepArchitecturalState })`：

- 记录被丢弃的 ROB 项、译码队列项、挂起 TRAP 与换段前状态；
- 清空 ROB、保留站、译码队列、`fault`/`trapReported`/`halted`；
- 重命名表全部恢复为 `arch`；`keepArchitecturalState=false` 时 `arch` 也复位为初值；
- 周期号不回退，时间线追加一条 `kind:'replace'` 快照，含 `replaced` 明细；
- 程序 `segments` 记录 `{atCycle, source, keepArchitecturalState, reason}`。

### 保存与重放

`exportRecord(machine)` 产出 `kind:'ooo-lab-record'`、版本、程序段、配置、摘要与
逐周期 `timeline`。`digestTimeline` 用 FNV-1a 32 位对快照 JSON 做摘要。

`replayRecord(record)`：

- 从第一段程序复位执行；
- 每当机器周期达到记录中某段的 `atCycle`，就在同一周期调用 `replaceProgram`；
- 循环到记录保存的 `savedAtCycle`（默认跑完）；
- 逐快照 JSON 比对得到 `firstDifference`，同时用保存时间线自身的摘要验证记录未被篡改
  （`savedDigestValid`）；`identical` 要求两者都成立。

## 界面结构（src/ui.js）

- 单一 `state`：`machine`、`viewIndex`、定时器、`readonly`、`savedRecord`。
- `renderAll` 从当前快照渲染六块面板 + 时间线 + 事件日志；所有渲染均为纯 HTML 字符串，
  不依赖运行时 DOM 事件（便于历史快照只读回看）。
- 实时执行时 `stepOnce` 调机器；查看历史时不推进机器，只移动 `viewIndex`；
  “只读：保存的时间线”用轻量包装对象浏览记录内快照。
- 重放结果在“保存 · 载入 · 重新播放”卡片中显示摘要一致性与首个差异快照。

## 构建（tools/build-app.mjs）

不引入打包器：把 `core.js`、`scenarios.js`、`ui.js` 依次拼接，删除 `import`/`export`
语句，注入 `src/shell.html` 与 `styles.css`，输出单文件 `app/index.html`。
`tools/check-app.mjs` 用 `vm.Script` 做语法检查，并把内联脚本中的 core 段抽出为临时模块，
跑一遍含“年轻 TRAP 被错路径丢弃”的程序，验证保存重放一致。

## 测试设计要点

- 断言都基于周期快照的公开字段（`issue[].tag/sources`、`rob[]`、`rename`、`arch`、
  `commits[]`、`squashes[]`、`report`），而不是内核私有变量，保证测试对应界面可观察事实；
- 顺序提交测试验证“#1 已完成但队首未提交”的周期确实存在，并检查该周期架构值未更新；
- 异常位置测试同时验证报告周期、TRAP 自身提交事件与指令序号；
- WAW 测试找到旧写者写回周期，检查只唤醒 `#1`、ADD 等待 `#1`、旧提交后架构值旧而映射新；
- 分支回退测试构造错路径先执行完成的时序，检查丢弃集合、`r3` 映射恢复、标签编号不复用；
- 保存重放测试覆盖无换段与有换段两种记录，并人为篡改快照验证首个差异定位。
