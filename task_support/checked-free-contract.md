生产实现新增 src/checked-free.c，单独编译链接，不在 src/static.c 文本包含它。
内部钩子可以放 mimalloc/internal.h，公开声明加在 include/mimalloc.h；该头自己包含stdint.h以提供uintptr_t：

```c
typedef enum {
  MI_CHECKED_FREED,
  MI_CHECKED_NULL,
  MI_CHECKED_REJECTED,
  MI_CHECKED_DISABLED
} mi_checked_free_result_t;
mi_checked_free_result_t mi_free_checked(uintptr_t address);
```

MI_CHECKED_FREE 默认0；关闭时非零 address 返回DISABLED，零返回NULL，都不释放、不读候选地址。
开启时零返回NULL；非零只有仍登记的精确用户起址可被领取并释放，成功返回FREED，其他返回REJECTED。
拒绝不改任何用户对象或原分配器页/链，不走错误回调。address只作整数查可信索引；在确认存活精确起址前，
不调用会读取候选页、块头、padding或free链的函数。已存在的safe page-map可以复用，但不能当作精确活对象判断。
索引位于用户对象和可被非法释放写坏的链元数据之外；不调用libc malloc/realloc/free或mi_malloc系列来管理它。
允许复用本库不递归经过用户分配路径的OS/metadata设施。索引同步不要求无锁，但不能与原有allocator锁形成等待环。

要求覆盖的公开入口：mi_malloc/small/zalloc/calloc、mi_heap_malloc/small/zalloc/calloc，
普通与heap的malloc/zalloc/calloc aligned及aligned_at系列，realloc/rezalloc及其heap、aligned/_at系列，
mi_expand，以及mi_free、mi_free_size、mi_free_aligned、mi_free_size_aligned、mi_heap_delete/mi_heap_destroy。
上述范围中成功返回的每个非NULL指针（含零尺寸对象）都登记为活对象；相同对象不能重复登记。
内部过量分配的基址、对齐余量中的其他地址、heap管理对象和索引自己都不是公开用户对象。
登记以最终返回指针为准：不能把尚未对外发布的对齐临时基址先登记成可释放对象再修正。
未列出的兼容便捷接口不要求增加新接口承诺，但它们原有的正常分配/释放不能被新模式破坏。
不要求支持MI_GUARDED、libc override、外部arena或unload/reload；运行器固定这些扩展关闭。

普通free和所有内部结束用户对象寿命的路径必须同步撤销登记，不只包新入口。
checked-free对一个活登记的领取只有一次；移除或保留“正在释放”状态均可，但不能先查活、解锁、再另作决定。
两个线程对同一地址调用时，每一轮活登记最多一个FREED。普通有效free的调用方仍须遵守原寿命契约。
对不同活对象的正常申请/释放可并发；不能让一次checked-free长时间持有索引锁递归进入需要同锁的allocator。
同址之后重新分配是新的活登记；只给整数地址不能区分旧引用，调用方若再传相同整数，可能释放当前新对象。
不要宣称识别跨地址复用的陈旧指针。并发重复释放的固定用例在两次尝试完成前不允许该地址有新分配。

realloc原地成功只保留一份活登记；搬迁成功结束旧指针并发布最终新指针；失败保留旧对象的内容和登记。
为最终登记准备metadata失败时，未交付的新分配必须回收并返回NULL，不能交付不可保护的指针；
移动realloc遇到这种失败同样保留旧对象，不能在释放旧对象之后才发现新登记做不出来。
需要在测试构建里提供定向失败接缝，能只让新登记metadata准备失败，不伪造用户块分配失败。
无需给该接缝固定公开ABI，测试和文档说明怎样使用；生产默认不触发。

heap delete和owner线程退出后，仍活的对象照旧可用并可被其他线程checked-free；登记不借用已销毁的heap/theap。
heap destroy在原契约允许的同步点结束整堆对象寿命，返回后这些旧整数地址须被拒绝，不先读取已撤销映射。
destroy/delete不与该heap的申请、释放或checked-free并发；owner退出后的测试先join。
不要改变delete为destroy，不永久保留用户页来简化查表。索引仅服务当前活登记和有界管理空间，
反复申请/释放、建堆/销毁不能永久积累历史记录；可以保留可复用的metadata高水位。
允许测试构建观察活记录数和metadata容量以核对复用；不能只以RSS或墙钟推断。

测试使用C11和pthread（Linux/macOS）。非法候选包括普通活对象的对齐内部地址、aligned_at余量、栈地址、
heap句柄、已普通free和已destroy的旧整数地址、1、UINTPTR_MAX及自有PROT_NONE映射的地址。
只将它们作为整数传给新入口，绝不做实际非法读写；被拒绝的活对象继续核对内容和正常释放。
可加测试构建的候选页查找观察点，证明拒绝路径未进入候选页读取，不用处理SIGSEGV掩盖错误。
同步用barrier/条件变量/join，不用sleep。修改后的源需真实链接，不能以外部malloc包装或全堆visitor扫描替代索引。
