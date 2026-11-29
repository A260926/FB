公开接口（新增include/tre/memo.h，包含stddef.h/stdint.h/tre.h）：
```c
typedef struct {
 uint64_t state_visits, cache_hits, cache_inserts, evictions;
 size_t peak_entries;
} tre_memo_stats;
int tre_regnexec_memo(const regex_t *preg,const char *bytes,size_t length,
 size_t nmatch,regmatch_t pmatch[],int eflags,size_t capacity,tre_memo_stats *stats);
```

preg是仍存活的正常TRE编译结果，输入显式字节长度0..INT_MAX，可含NUL，空输入允许非NULL哨兵指针；preg/bytes/stats不可为NULL，nmatch非零时pmatch不可为NULL。非法参数返回REG_BADPAT、清零stats，不读写pmatch；内存不足REG_ESPACE。调用不会修改regex和输入。仅接受byte-only精确模式及REG_NOTBOL/REG_NOTEOL/REG_BACKTRACKING_MATCHER，其他eflags返回REG_BADPAT；不扩展approx、宽字符、流回调。普通无backref表达式也由这一入口的生产backtrack路径处理，以便统一检验缓存，不得转调parallel隐藏工作。REG_NOSUB保持原语义。

成功、无匹配及所有普通捕获偏移，必须与tre_regnexecb(..., REG_BACKTRACKING_MATCHER)完全相同（不要求失败时pmatch是什么值）。沿用POSIX最左最长及tre_tag_order；不是左分支优先。capacity=0禁用缓存但仍通过同一改造后的执行器计数。缓存仅在一次调用内存活，regex和输入可在不同调用中交错使用；命中不能将先前调用的文本/flags/捕获混入本次。所有pmatch偏移按字节。

核心是“已经确定没有任何可达接受后继”的负缓存。只在当前搜索子树的所有候选都正常探索完、且一条接受路径都没有时记录；即使某条接受路径没有改善全局最优捕获，也仍然是接受，不能当负结果。不能以尚在递归栈中的状态作为已失败；不能把回溯恢复、候选重试或更晚起点简单当成子树结束。正确性优先，不得通过删掉backref或捕获来获得命中。

key至少区分搜索起点、TNFA位置、文本位置及影响未来接受性的上下文。未来可能读取的捕获应由编译TNFA上的反向活性分析决定，而不是把所有捕获标签永远塞进key：某个tag在所有未来读取前都会被覆盖，则旧值不应参与。tre_fill_pmatch会根据父捕获范围使子捕获失效，所以需要覆盖这些依赖；没有参与的组不能和空组混淆。当前位置代替end_tag的情况也要保持。允许保守多保留真正可能被读取的tag，但“所有tags始终活跃”的退化路线不满足工作量对照。key必须保留可影响空backref循环判定的states_seen上下文，或者对这类上下文明确跳过缓存；跳过时继续原匹配，不能拒绝原本合法的空引用表达式。直接用hash不比较完整key不行。

capacity是条目数上限：驻留已完成负条目和正在搜索的候选key合计不能超过capacity。淘汰策略自行选，满时可放弃记录或者安全淘汰，不能改变匹配结果；淘汰不得使尚未证明失败的key突然变成命中。每条记录的tag与guard空间由pattern大小决定，不能随尝试路径数量或调用历史无限增长。启用的辅助key/缓存状态不能另有一份不受capacity约束的历史表；原回溯器本来需要的活跃栈不计入缓存条目。

state_visits必须在真正进入每个TNFA状态时计数，包含final和空引用guard拒绝；尝试到已完成负缓存的候选并命中则只增加cache_hits，不再增加该候选state_visits。初始化和更晚起点进入TNFA也一样计数。cache_inserts只计完成负条目首次提交（更新相同完整key不多计），evictions计被替换的已完成条目，peak_entries包括尚在证明中的候选key。统计是实际工作证据，不能由输入长度估算或事后硬填；允许不同正确方案计数不同，不要求某个固定绝对次数。

性能对照都使用本地短串，无计时要求：pattern为`^(a|aa)*\1b$`以及`^((a|aa)*)\1b$`，输入为16个a加!，capacity至少65536（工作用例可取262144）。对每个pattern，启用版本必须实际命中且state_visits不超过capacity=0同输入的1/4。再选两种含至少8个无关历史捕获的嵌套/分支变体，用相同文本、相同条件比较；这些组必须不被任何未来backref读取并且在回溯中有多种tag历史，不能只是末尾加空壳，防止以完整捕获向量当key。解释变体为什么属于无关历史而非改变引用目标，保证旧引擎在短串内可以跑完。这里不承诺所有backref正则线性时间，也不因capacity很小而承诺加速。容量1/2的淘汰对照只要求结果正确、条目受限。

新增实现辅助文件放lib/，真实执行修改落在tre-match-backtrack.c及regexec.c，必要的活性计划可接tre-compile.c/tre-internal.h或独立memo计划；不得从pattern重解析另写一套解释器，也不得只反复调用旧regexec。保留旧API及生产构建，新增lib/*.c会被随附静态库构建脚本编入；同时更新lib/Makefile.am的库源码。

新测试tests/memo_cases.c注册equivalence、capture_keys、work三组。短串穷举可对照旧入口，另给至少两个手算捕获。必须区分：同state/pos不同未来引用捕获；不同无关捕获历史本可合并；已有较长获胜结果后遇到较短接受；空引用循环；非零搜索起点；capacity0与小容量；同regex换文本和flags；REG_NOSUB及含NUL字节。不要把期待值从新缓存入口反填。
示例examples/memo_redos.c先对照正常backref的全组捕获，再比较一条上述短拒绝输入的开/关缓存统计，断言真实命中和至少4倍state_visits下降，打印MEMO_DEMO_OK。失败要非零退出。
