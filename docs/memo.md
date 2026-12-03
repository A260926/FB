# TRE backtrack 失败缓存（`tre_regnexec_memo`）

本目录为 byte-only 构建中的 TRE 回溯匹配器增加了一层**单次调用内有效、容量可控的负结果缓存**，
用于缓解 `^(a|aa)*\1b$` 一类合成歧义拒绝串造成的重复后缀搜索（ReDoS 工作放大）。
实现完全沿用原解析器与编译出的 TNFA，不重新解释表达式，也不转调 parallel 匹配器。

## 公开接口

`include/tre/memo.h`（只包含 `stddef.h` / `stdint.h` / `tre/tre.h`）：

```c
typedef struct {
  uint64_t state_visits;   /* 真正进入 TNFA 状态的次数（命中缓存不计） */
  uint64_t cache_hits;     /* 完整 key 命中已完成负条目次数 */
  uint64_t cache_inserts;  /* 新的完成负条目首次提交次数 */
  uint64_t evictions;      /* 被替换的已完成条目数 */
  size_t   peak_entries;   /* 驻留条目 + 在途候选 key 的峰值 */
} tre_memo_stats;

int tre_regnexec_memo(const regex_t *preg, const char *bytes, size_t length,
                      size_t nmatch, regmatch_t pmatch[], int eflags,
                      size_t capacity, tre_memo_stats *stats);
```

返回值、最左最长位置与全部普通捕获偏移与
`tre_regnexecb(preg, bytes, length, nmatch, pmatch, REG_BACKTRACKING_MATCHER)`
完全一致（由 `tests/memo_cases.c` 与 `task_support` 脚本验证）。

参数边界：

- `preg` 必须是仍存活的正常 `tre_regcomp*` 结果；`bytes`/`stats` 不可为 NULL；
  `nmatch != 0` 时 `pmatch` 不可为 NULL；`length` 域为 `0..INT_MAX`，可含 NUL，
  空输入允许非 NULL 哨兵指针。
- `eflags` 只接受 `0`、`REG_NOTBOL`、`REG_NOTEOL`、`REG_BACKTRACKING_MATCHER`
  （按位或组合）；其它位、非法参数返回 `REG_BADPAT`，清零 `stats`（stats 非 NULL 时），
  且不读写 `pmatch`。分配失败返回 `REG_ESPACE`。
- 不支持 approximate、宽字符、`tre_str_source` 流回调；这些路径仍走原有入口。
- `capacity == 0` 关闭缓存，但仍经过同一个可计数的 memo 回溯执行器，
  `state_visits` 照常统计。

## 缓存什么时候生效、什么时候绝不记录

缓存的是**已经完整走完、且没有任何接受后继的搜索子树**的失败结论：

1. 每个候选子树由 `bt_memo_explore()` 递归枚举其全部匹配出边；只有返回
   “本 subtree 到达过 final” 为假时，才把该配置提交为负条目。
2. 只要子树中出现过一条接受路径——即使它没有改善全局最左最长获胜结果
   （`match_eo`/`tre_tag_order` 比较）——也**不会**记为失败。
3. 尚在递归栈中证明的 key 不进入哈希表；在途候选只通过 `inflight` 计数参与容量账。
4. 命中只可能命中“已完成的负条目”；hash 仅用于分桶，查找时逐字比较完整 key，
   绝不凭 hash 相等就复用。

因此缓存不会省略任何成功分支、不会拒绝合法的空引用表达式，也不会用不完整 key 换加速。

## key 的构成与捕获标签活性

key 快照（`lib/tre-memo.c` 的 `tre_memo_key_t`）按顺序包含：

1. 搜索起点 `root_start`（外层 start 位置循环的起点）；
2. TNFA 位置：当前状态首条转移在 `tnfa->transitions` 中的扁平槽位
   （同一编译结果内唯一标识一个 TNFA state）；
3. 文本位置 `pos`（已消费字节数）；
4. 该状态下**未来可能被 backref 读到的捕获标签**的当前值；
5. 完整的 `states_seen` 空引用循环保护向量（长度 `tnfa->num_states`）。

活性集合由编译后的 TNFA 做反向 may-liveness 不动点得到
（`tre_memo_plan_create()`）：

- 一个 backref 状态读取的标签集合 = 该 backref 编号对应 submatch 的
  `so_tag`/`eo_tag`，加上 `tre_fill_pmatch()` 父组范围失效所依赖的
  全部祖先 submatch 的端点标签；`end_tag`（等于 `num_tags`）映射到当前
  文本位置 `pos`，已由 key 的位置字段覆盖。
- 每条转移携带的 `tags[]` 是该边对标签的覆写；不动点方程为
  `L[r] = R[r] ∪ ⋃_{e:r→d} (L[d] \ Write(e))`。
  某个标签若在所有未来读取之前都被覆写，或根本不会被任何未来 backref 读取
  （例如 8+ 个无关嵌套/分支历史组），就不进入 key——不同回溯历史因此可以安全合并。
- 允许保守地多保留真正可能被读取的标签；“所有 tag 永远参与 key”的退化做法
  不会通过 `tests/memo_cases.c` 的 work 组工作量对照。

空 backref 的循环保护 `states_seen` 上下文完整进入 key；执行器还逐行复刻了原
迭代回溯器的 guard 生命周期（共享数组、backref 成功时按空/非空置位、
弹出“目标为 backref 状态”的 choice frame 时按 `state_id` 清槽、
首条匹配边为主路径、其余边按压栈逆序探索、初始状态同理），
所以 `(a*)(b*)\2` 这类依赖原引擎 guard 泄漏行为的边界用例与旧入口逐字节一致。
若未来需要对某类上下文更保守，可直接跳过该 key 的查找/记录，而不影响匹配。

## 容量与内存所有权

- `capacity` 是条目数硬上限。缓存为开链哈希表（桶数为不超过 `1<<20` 的二次幂，
  冲突由链表保证正确），每个节点持有一份定长于 pattern 的 key 快照
  （live tag 数 + `num_states` 个 guard 整数），记录空间只随 pattern 大小和
  条目数增长，不随尝试路径数或调用历史增长。
- 准入采用预算计数：`驻留条目 size + 在途预留 inflight <= capacity`
  才为新候选预留；预算不足时该子树照常完整搜索，只是不记录（“满时不记录”策略）。
  提交时若表满，另有 FIFO 安全淘汰（`evictions` 计数），被淘汰的只是已证明的
  完成负条目，绝不会淘汰尚在证明中的 key。
- 所有 plan/cache/key/节点内存都由 `tre_regnexec_memo()` 一次调用创建、
  在调用返回前由 `tre_memo_ctx_destroy()`（连带 `tre_memo_plan_destroy()`）
  释放；执行器的工作 `tags`/`guard`/`pmatch` 与递归帧的临时数组同样在调用内释放。
- **缓存只在单次调用内存活**：没有任何跨调用/跨 regex/跨输入的全局表或静态可变状态；
  同一 `regex_t` 与同一输入可在不同调用、不同 flags、不同 capacity 下交错使用，
  不会混入先前调用的文本、flags 或捕获。`regex_t` 与输入缓冲区只读，不被修改。
- 原回溯器本来需要的活跃递归/choice 栈不计入缓存条目；缓存自身没有另设不受
  capacity 约束的历史表。

## 生效边界与性能预期

- 工作量证据全部来自实际计数：work 组对
  `^(a|aa)*\1b$`、`^((a|aa)*)\1b$` 及两个含 ≥8 个无关历史捕获的变体，
  在 16 个 `a` + `!`（17 字节）上要求 capacity=262144 时 `cache_hits > 0`
  且 `state_visits * 4 <= capacity=0` 的 `state_visits`
  （本机参考实现约有 150–200 倍下降；示例 `examples/memo_redos.c` 打印实测值）。
- 这不是对任意 backref 表达式线性化的承诺：backref 匹配本身仍是 NP 完全的
  回溯枚举；capacity 很小（1/2）时不承诺加速，只保证结果正确与条目受限。
- 验证：`bash task_support/run.sh baseline` 为旧构建对照；
  `bash task_support/run.sh target` 会构建生产静态库、编译并运行
  `tests/memo_cases.c`（equivalence / capture_keys / work 三组）、
  `task_support/api_smoke.c` 与 `examples/memo_redos.c`，最后重跑旧匹配对照。
  另有约 19.7 万项旧入口差分检查（短串穷举、NUL、起点、flags、容量）全部一致。

## 涉及文件

- `include/tre/memo.h`：公开 API 与统计结构。
- `lib/tre-memo.h` / `lib/tre-memo.c`：TNFA 活性计划、完整 key、有界缓存。
- `lib/tre-match-backtrack.c`：新增 `tre_tnfa_run_backtrack_memo()`
  递归子树执行器（原 `tre_tnfa_run_backtrack()` 保留给旧入口，行为不变）。
- `lib/regexec.c`：新增 `tre_regnexec_memo()` 参数校验、tag/pmatch 接线与
  `tre_fill_pmatch()` 复用。
- `lib/Makefile.am`：把 `tre-memo.c`/`tre-memo.h` 加入生产库源码
  （`task_support/build.sh` 按 `lib/*.c` 通配自动编入）。
- `tests/memo_cases.c`、`examples/memo_redos.c`：回归与演示。
