# 连续块检测模式

在 libyara/include/yara/scanner.h 声明 int yr_scanner_set_contiguous_mode(YR_SCANNER *, uint32_t max_states)。正数启用，0恢复原模式；未启用时旧行为完全保留。只能在扫描之间设置；ERROR_BLOCK_NOT_READY意味着一次扫描仍未结束，期间改模式返回ERROR_INVALID_ARGUMENT且原会话可继续。每个scanner独立，共享rules不共享候选或临时数据。

实现放入新建 libyara/re_stream.c，接入真实compiler/parser、scanner及匹配发布路径，不另写规则解析器或条件VM。编译受支持模式时保留能从模式起点向前执行的程序或等价内部表示，使用原解析的AST与优先级。现有atom只保存局部前后向验证入口，保存AC状态本身不足以实现新模式。每个输入字节只进入一次流式推进；各活跃候选可分别处理它，但不能每来一块就重新扫描已处理前缀。不得拼接整条连续地址区或靠固定重叠尾窗重放现有scan_mem。新的模式不受YR_RE_SCAN_LIMIT的4096字节验证跨度限制，匹配长度由实际输入决定，但仍须能放入原YR_MATCH.match_length；跨度超过INT32_MAX返回ERROR_INVALID_ARGUMENT并清理，不能截断长度。

本次支持ASCII字面量和普通正则：字节、点号、字符类及其否定、连接、非捕获语义的括号/分支、*、+、?、有限重复、贪婪/非贪婪、^/$，修饰支持nocase、fullword、dotall。沿用YARA语法及禁止混用贪婪风格的原限制。对每个起点按原分支/重复优先级选取一个完整结果，各不同起点仍分别计数。对于处于旧验证跨度内的模式/输入，偏移和长度应与原单块扫描一致；对更长输入延续同一正则语义，不因4096而截断。用 /A[bc]*Z/ 及 A+5000个b+Z 可以得到起点0、长度5002，不能只让短的字面量跨块。

新模式不扩展hex、wide、xor、base64、可匹配空串的模式、模块导入、进程扫描、条件中的uintXX内存读取及FAST_MODE；这些组合在读第一个block前返回ERROR_INVALID_ARGUMENT，不静默退回旧路径。普通字符串存在/计数/#、偏移/@、长度/!、整数比较和布尔规则条件通过原VM消费完整匹配；不增加规则语法。启用针对本次编译得到且带完整模式表示的rules，若持久化产物缺该表示，明确拒绝启用；不要求新模式扩展历史编译规则文件格式，旧模式原有save/load照常工作。

传入iterator的非空块地址严格递增、互不重叠，base+size不超过INT64_MAX；相邻地址属于同一个连续run，正缺口或fetch_data返回NULL结束上一run，之后重新起run。每个run的^/$、词边界按run的真实首尾解释，不能按物理块首尾解释；空块不切断run。倒序、重叠、地址回绕返回ERROR_INVALID_ARGUMENT。next/first/fetch_data及ERROR_BLOCK_NOT_READY按原iterator约定调用。next可以立即覆盖上一块的全部内存，不能保留该块指针以后再读。ERROR_BLOCK_NOT_READY既不代表run结束也不代表EOF，此时不得执行条件VM、发布规则回调或完成待决右词边界；恢复后从下一个未处理字节继续。真正EOF或地址缺口才能收口贪婪候选、$及fullword右边界。比如 /A[bc]*Z/ fullword 在一块末尾见到Z，还要等后面是单词字符、分隔符还是真EOF，不能提前把候选算进#。

max_states限制单个scanner持有的活跃执行/待决状态记录总数，记录应区分字符串、绝对起点、程序位置及重复计数等影响未来匹配的内容，不能只数规则。达到上限且需要新增记录时返回ERROR_TOO_MANY_RE_FIBERS，结束此次扫描并清理临时态，不能当作不匹配或丢弃较早起点来腾空间。可以去重等价状态，但不能合并不同起点而丢掉#、@、!。候选只允许保存有界状态和最多YR_CONFIG_MAX_MATCH_DATA字节的匹配前缀；已确认结果沿用原matches_notebook和YR_MAX_STRING_MATCHES限制，不另留整流或所有原块。长匹配的match_length是真实总长度，data/data_length只保存真实前缀，不能借用已失效block或填造零字节。

默认旧模式、新模式关闭后、一次永久错误后的普通扫描，原匹配/资源/回调约定继续工作。暂停时保留候选，destroy或永久错误时释放；超时、callback中断沿用原错误清理，不留后台线程。交错推进两个共享rules的scanner不能串状态。规则回调只在真正扫描完成时发生，回调里的offset/length/snippet来自此次真实结果。

测试三组Priority、Boundaries、Lifecycle通过task_support/check.h注册。覆盖同起点的贪婪选择、非贪婪、重叠起点；跨块literal/regex、fullword真伪边界、^/$、长于4096、缺口、临时未就绪、复用瞬时buffer；上限耗尽、交错scanner、永久错误后正常扫描、关闭模式恢复旧行为。用独立手算结果、必要时原单块对照，不仅比较两次新接口。固定消费者只查两个小正常结果，不替代新增语义测试。新增 examples/contiguous_scan.c 自行构造同一长串，按137字节的瞬时块扫描并实际检查长度5002，输出 CONTIGUOUS_DEMO length=5002；实现、新测试及示例均用C。
