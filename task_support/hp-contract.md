新增 regressions/ck_hp/explore.h，C99 公共接口如下；实现分在 explore.c（搜索/重放）、
client.c（真实 CK 客户端步骤）和 monitor.c（独立池代次与析构监视）。

```c
#include <stddef.h>
#include <stdint.h>
typedef enum { HC_CORRECT, HC_SKIP_RECHECK, HC_EARLY_CLEAR } hc_mode;
typedef enum { HC_CLEAN, HC_VIOLATION, HC_LIMIT, HC_INVALID } hc_status;
typedef enum { HC_NO_ERROR, HC_RECLAIMED, HC_STALE_GENERATION, HC_DOUBLE_DESTROY } hc_violation;
typedef struct {
  unsigned readers;       /* 1 or 2 */
  unsigned rounds;        /* writer cycles: 1 or 2 */
  unsigned republish;     /* 0 or 1; rounds=2 requires republish=1 */
  hc_mode mode;
  unsigned max_steps;     /* 1..64, per schedule */
  uint64_t max_prefixes;  /* positive, including empty prefix */
} hc_config;
typedef struct {
  uint64_t prefixes, terminals, states, merged;
  int complete;
  hc_violation violation;
  unsigned slot, expected_generation, actual_generation;
  size_t witness_len;
  uint8_t witness[64];
} hc_report;
hc_status hc_explore(const hc_config *, hc_report *);
hc_status hc_replay(const hc_config *, const uint8_t *, size_t, hc_report *);
```

任务限单进程协作调度的顺序一致模型。每个 CK 调用是不可分割步骤，不模拟函数内部
指令交错、硬件弱内存或任意业务代码。原库不改算法、不开后台线程。
角色0..readers-1为读者，角色readers为写者；调度字节就是下一步运行的角色。
每个新前缀从全新初始化的真实 ck_hp_t 和 record 重放；不能 memcpy 内部 intrusive 结构。
使用原 ck_pr 指针操作、ck_hp_set_fence、ck_hp_retire、ck_hp_reclaim；不是纯模型替代。
度数1，每个角色有自己的 record，threshold=1，retire 与 reclaim 分步，不用自动 free 合并它们。

池含4个固定地址槽，最初0号槽为第1代、payload=0x10+generation、root指向它。
未发布槽最初空闲。generation每次从空闲槽构造对象时加1，地址不变。
析构回调只把该代标为已回收、记录原因，不实际free池的存储；同一代二次析构是独立错误。
hazard节点按对象代次维护，回收后才可复用其物理槽。测试不得真的悬空读写。

每个读者只成功读取一次，CORRECT有以下步骤：
LOAD用ck_pr_load_ptr读取root，保存候选地址和观察到的代次；NULL则结束；
PUBLISH用ck_hp_set_fence发布候选；RECHECK重新读取root，地址不等则清槽回到LOAD，
相等则绑定此刻这个地址当前代次（允许发布前曾回收并同址重用）；USE经监视器核对存活
和绑定代次后才读payload，最后CLEAR清hazard并结束。步骤不可合并。
HC_SKIP_RECHECK跳过RECHECK，直接带LOAD时的代次进入USE；
HC_EARLY_CLEAR保留RECHECK，但把CLEAR作为独立步骤放在USE之前；USE后直接结束。
这些是受控错误客户端，不是声称CK上游存在漏洞。

写者每轮：UNLINK用ck_pr_fas_ptr把root换成NULL并保存旧对象；RETIRE把旧对象交给
自己的ck_hp_retire；SCAN调用真实ck_hp_reclaim；若republish，PUBLISH选择编号最小的
已回收/从未使用槽、构造下一代并发布为root。之后开始下一轮或结束。
republish=0时SCAN后结束。若UNLINK拿到NULL则这一轮无retire，仍执行SCAN；
池暂时无可用槽时该角色的PUBLISH不可运行，其他角色继续；所有角色不可运行且未全结束
是未探索完的边界，不能报CLEAN。正式读者/写者结束后可清空hazard并回收剩余退休对象，
这些清理不纳入见证步数，也不能在清理后补造此前不存在的访问错误。

监视器只由对象构造、真实析构回调、成功保护重读/指定错误客户端的代次绑定更新。
USE之前若已回收报HC_RECLAIMED；地址已是新代而绑定仍是旧代报HC_STALE_GENERATION。
不能因为地址相同就忽略代次，也不能把CORRECT发布前的合法同址再出现误报。
不靠检查CK的pending/free链猜“已经回收”，也不让搜索器预填期望错误。

explore构造可达状态图，按长度优先、同长度按角色字节字典序扩展，返回最短、字典序
最小的首错见证。必须合并等价状态，不能把完整调度前缀当状态键。键使用槽号和代次，
不能含宿主地址、填充字节或完整历史；必须保留影响未来行为的客户端位置/局部值、root、
对象寿命、hazard和各owner退休顺序等信息，碰撞须完整比较，不以哈希相等代替等价。
写说明解释为什么相同键的后继和错误归属相同，尤其说明同地址不同代次不能错误合并。
每个新状态保留最早的最短代表前缀；实际CK状态仍靠从新域重放该前缀取得，不拷贝内部链。
prefixes统计实际重放的候选前缀（包括空），states统计唯一正常状态，merged统计等价
命中数；terminals统计唯一的全角色结束状态。正常双读者用例须真的发生merged>0。
max_prefixes或max_steps使仍有可运行后继未探索时返回HC_LIMIT，complete=0；
只有全部界内行为已经闭合且无截断才HC_CLEAN、complete=1。不能用随机种子采样冒充穷举。
找到VIOLATION时complete=0，报告首错槽和期望/实际代次；其他结果violation为NO_ERROR。

replay只运行给定选择，不做搜索；每字节必须对应可运行角色，不合法或首错后仍有尾随
字节返回INVALID。以全角色结束收尾且无错返回CLEAN、complete=1；合法但未结束的前缀
返回LIMIT、complete=0。首错正好在末字节则返回VIOLATION，带完全相同见证及代次。
replay不受max_prefixes影响，但检查max_steps。空指针、无效配置、超长输入、分配失败
返回INVALID并把可写report清零；API调用由宿主串行，不要求重入；所有运行的数据彼此独立，报告不含进程地址或借用指针。

explore_fuzz.c只将有限字节映射到合法配置（不从字节构造指针），限制每次搜索资源。返回VIOLATION时必须用hc_replay验证首错相同，差异立即失败；固定驱动和Fuzzing共用该函数。
