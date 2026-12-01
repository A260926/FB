# TTA1 单帧恢复（tta_recover）

本目录在原始 libtta（TTA1 编解码，`libtta.c` / `libtta.h` / `filter.h`）之上
新增了一条独立的恢复路径：`tta_recover.h` / `tta_recover.c`，并由
`task_support/build.sh` 中对根目录 `*.c` 的通配编译自动编入静态库
`.task-build/libtta.a`。原有编解码接口与实现保持不变。

## 接口

```c
#include "tta_recover.h"

int tta_recover(FILE *input, FILE *output,
                const struct tta_recover_limits *limits,
                struct tta_recover_report *report);
```

- `input`：可寻址（可 seek）的二进制 TTA1 文件，调用时从偏移 0 解释；
  函数只读取，绝不改写源文件。
- `output`：与 `input` 不同的可寻址二进制 `FILE *`，调用前为空且位于 0；
  成功后写入小端交错 raw PCM（16 bit 为每采样 2 字节 LE；24 bit 为每采样
  3 字节打包 LE），采样顺序为声道交错，帧顺序与源帧编号一致。
- 返回码：

  | 常量 | 值 | 含义 |
  |---|---:|---|
  | `TTA_RECOVER_OK` | 0 | 恢复并写出成功 |
  | `TTA_RECOVER_INVALID` | -1 | 空指针、`limits` 非法等参数错误 |
  | `TTA_RECOVER_FORMAT` | -2 | 不是受支持的 TTA1 / 头 CRC 错误 / 结构越界 |
  | `TTA_RECOVER_NO_PATH` | -3 | 扫描窗口内没有完整闭合的后缀候选 |
  | `TTA_RECOVER_AMBIGUOUS` | -4 | 存在两个及以上完整后缀候选 |
  | `TTA_RECOVER_LIMIT` | -5 | 唯一性扫描尚未完成即耗尽 `max_work` |
  | `TTA_RECOVER_IO` | -6 | 输入/输出 FILE 的底层 I/O 错误 |
  | `TTA_RECOVER_NOMEM` | -7 | 内存分配失败 |

`struct tta_recover_limits`：

- `uint64_t scan_bytes`：首个失败帧起点 `b` 之后枚举窗口的字节数，
  取值 **1..1048576**。候选位置为 `b+1 .. min(b + scan_bytes, 文件末尾)`，
  每个字节位置都作为“下一源帧”的候选起点，不找到第一个就停止。
- `uint64_t max_work`：**正整数**规划预算，单位见下。

`struct tta_recover_report`（仅在规划成功、提交计划后填充；规划失败时
调用方的 `report` 与 `output` 保持原值）：

- `samples_written`：按**每声道采样帧**计的写出采样数（立体声 N 个时间
  位置报告 N，而不是 2N）。
- `lost_frames`：按等长全零恢复的帧数（完好流为 0）。
- `lost_frame`：丢失帧的**从 0 开始的源帧编号**；无损失时为 `UINT64_MAX`。
- `skipped_bytes`：采用的候选起点减去首个失败帧起点 `b`（完好流为 0），
  即被坏字节段占据的跨度。
- `probes`：规划中实际开始的帧试探数（顺序解析帧、失败帧、每个候选的
  每一后缀帧都各计一次）。
- `work`：规划实际累计消耗的工作量。

## 单帧损失假设

恢复模型严格限定为**恰好一个内部压缩帧不可信**：

1. 文件为无 ID3、无尾部标签的 TTA1：magic `TTA1`、`format=1`、
   16/24 bit、1 或 2 声道、采样率 8000..48000 Hz、总采样数（每声道）为正，
   且 22 字节头的 CRC32 正确。
2. 每个标准帧含 `floor(rate * 256 / 245)` 个采样帧；最后一帧取
   `samples % std` 的剩余长度；整除时最后一帧也是满长。总帧数 `F` 由头
   算出。
3. 22 字节头之后的 seek table 物理大小**只由 `F` 决定**：
   `(F + 1) * 4` 字节（`F` 个长度项 + 1 个表 CRC）。表中所有长度与表 CRC
   一律忽略，损坏或伪造成“看似正确”都不影响恢复，也不用于推断帧边界。
4. 先从正文起点（`22 + (F+1)*4`）按源帧编号严格解析：每帧都精确完成该帧
   全部 `采样帧 × 声道数` 个 Rice 符号（每帧 Rice/自适应状态重新初始化为
   `k0=k1=10`），再校验不足一字节的高位零填充与随后 4 字节小端 CRC32，
   由此得到下一帧的实际位置。不扫描魔数、不猜测边界；坏 unary、非法 Rice
   参数和算术越界都有界拒绝。
5. 允许的损失恰好是一个**内部帧**：它之前至少有一个通过完整检查的好帧，
   之后至少有一个好帧；坏帧自身不能通过完整帧检查，其余帧及顺序不变。
   若首个失败帧是第 0 帧或最后一帧，返回 `TTA_RECOVER_NO_PATH`
   （首尾损坏不在单内部帧假设内）。
6. 设首个失败帧起点为 `b`，对窗口内每个字节位置 `c` 枚举为下一源帧起点，
   并按源编号逐帧验证剩余帧的真实采样数、Rice 语法、零填充与 CRC，最后一帧
   的 CRC 结束位置必须**恰好等于物理 EOF**。全部位置扫描完后：
   零个完整后缀 → `NO_PATH`；多个 → `AMBIGUOUS`；恰好一个 → 唯一计划。
   即使中途已找到一个候选，也必须扫完整个窗口才能判定唯一性；扫描未完成
   而预算耗尽 → `LIMIT`。
7. 计划唯一后才开始输出：好帧走 **libtta 生产解码**（`tta_decoder_*`），
   丢失帧按其原源编号输出等长小端全零；好音频与短尾因此落在原采样位置。
   内存中只保留帧目录、流式扫描所需的少量缓冲和一帧 PCM，不保存整条 PCM。
   正式写出期间的 I/O 错误返回 `IO`，允许留下部分输出但不报告成功。

## 资源单位（scan_bytes 与 max_work）

- `scan_bytes` 的单位是**字节**，是候选起点枚举窗口的长度上界
  （`1 <= scan_bytes <= 1048576`），不是音频时长，也不是压缩帧大小。
- `max_work` 的单位是本实现定义的**规划工作量单位（bit/symbol）**，仅统计
  规划阶段所有帧试探的累计消耗：
  - Rice 负载实际消费的比特（unary 段含终止 0、binary `k` 位）；
  - 帧尾不足一字节的**高位零填充比特**；
  - 每帧末尾 **4 字节 CRC 的 32 比特**；
  - 每个**完整解码的残差符号另计 1**；
  - 失败的试探、被拒绝的候选、重复解析同样计入；每个试探都是全新解析，
    不存在跨试探缓存复用导致的虚增。
  - 头与 seek table 的跳过、计划确定后的正式生产解码与 PCM 写出**不计入**
    `work`。
- 判定为包含式：累计 `work <= max_work` 时预算用尽仍可成功（测试以一次
  宽松运行测得的 `work` 作为精确预算复核）；一旦累计超过 `max_work` 且
  唯一性扫描尚未完成，立即返回 `TTA_RECOVER_LIMIT`。放宽预算后用同一输入
  重试即可成功。

## 构建与验证

```bash
bash task_support/run.sh baseline   # 原编解码起点：三种 PCM 配置往返
bash task_support/run.sh target     # 新 API 探针 + tests/recover_contract.c
                                     # （boundaries/recovery/limits 三组）
                                     # + examples/recover.c 示例 +
                                     # task_support/verify_demo.c 逐点校验
```

- `tests/recover_contract.c` 基于 `task_support/check.h`，以
  `TASK_CHECK` / `task_cases` / `task_case_count` 注册
  `boundaries`、`recovery`、`limits` 三组用例，不包含 `main`（由
  `task_support/driver.c` 提供）。其中既有用真实编码器生成的非对称声音与
  不同长度坏字节替换，也有用独立位写入和独立 CRC 构造的小帧（准确边界、
  零填充、长 unary、短尾、紧贴 EOF），并包含“第一个候选只闭合一帧、不能
  闭合剩余后缀”的反例、无路径、首尾损坏、扫描边界、预算刚好用尽、找到候选
  后才超限、失败不输出与重试，以及用仅测试构建的帧探测替身覆盖多候选
  歧义分支。
- `examples/recover.c` 生成 8000 Hz 单声道 16 bit、16855 个采样的三帧
  声音 `x[i] = (i*71) % 6000 - 3000`，把中间帧 CRC 改坏并覆盖 seek table
  后调用 `tta_recover`，把 PCM 写到参数路径并打印真实报告；
  `task_support/verify_demo.c` 独立逐点检查前后原声与 `[8359,16718)`
  静音区间。

运行依赖仅为 C11 编译器、系统 `ar` 与 C 库（`task_support/build.sh` 使用
`cc -std=gnu11 -O2 -fwrapv`）。
