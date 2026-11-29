# 别名算术轨迹

每行一条，十进制无符号node ID严格递增但可有空缺，slot为0..15。空行允许，注释以#开始。格式：`set ID DST signed_decimal`、`add ID DST A B`、`sub ID DST A B`、`mul ID DST A B`、`div ID QDST RDST A B`。引用写成`ID.v`或`ID.q`/`ID.r`；只有div有q/r，其他有v。引用对应此前已经产生的结果版本，并且该版本此刻仍在其结果槽位。两源可以是同一版本；div两个输出槽必须不同，均可覆盖任一源的槽，源值在写回前同时读取。set可以覆盖任意槽。不能读取尚未存在、已被覆盖或错误角色的版本。原始ID在缩减后保留，不能重编号、替换引用或插入修复节点。

独立模型只用int64_t范围内[-(2^62-1),2^62-1]。加减乘先检查再运算，不能用有符号溢出检查溢出；div向零截断，余数与被除数同号或为0。除数不得0，结果也须在范围内。整个轨迹先经过模型有效性检查，任何无效节点均AF_INVALID，不进入生产执行。模型保留源值快照和版本槽位绑定，不以生产结果生成参考值。数字转mp_int、生产输出转回有界整数都要核实未截断；高位超范围也必须报告数值偏差。生产运算每步后比较该步所有输出，div按q后r顺序。每个slot独立初始化为mp_int，但只有set或输出后才有有效版本。重复调用之间不共享槽、版本、进程或回调状态。

合法轨迹才在子进程中重放，操作前发布当前node/op/alias，完成真实库调用后才调用可选after_op，之后核对输出。after_op仅是本地测试接缝，接收第一结果和div的第二结果，其他操作第二结果为NULL；正常库运行为NULL。它可以改写结果或raise信号来模拟故障，不替代真实运算。非MP_OKAY是AF_INTERNAL而非数值失败。子进程与父进程用有界IPC传递结果，信号导致AF_SIGNAL并携带最后开始的node/op，role=0。超时AF_TIMEOUT，role=0。不得等到子进程结束后才猜发生在哪个操作，也不能继承父候选的动态对象。stderr/stdout不作为故障身份。所有子进程均须回收，超时终止后等待确认，不遗留进程。

AF_MISMATCH的role为1(v/q)或2(r)。alias_mask四个位依次表示第一输出槽==A槽、第一输出槽==B槽、第二输出槽==A槽、第二输出槽==B槽，非div后两位0，set为0。首故障指纹是(status,node,op,role,alias_mask,signal)，其中signal仅AF_SIGNAL有效，其他设0。checked_nodes记已完成比较的节点数。AF_INVALID不被当作可缩减故障。AF_TIMEOUT、AF_INTERNAL均不能作为缩减目标；af_minimize收到这两种状态返回非零且*out=NULL。AF_CLEAN/AF_INVALID的输入可返回原文副本，但minimal=0。有效目标只接纳完全相同指纹的首次失败，不能仅比消息或退出码。

删除规则是按原ID递增尝试删除单节点，任一引用/槽位绑定失效则拒绝。字面量规则：set值x!=0时依次尝试0、同号1、向零的x/2，去重且只保留绝对值严格减小的值；0无候选。按node顺序、删除先于字面量，接受后从首节点重新开始。每次运行一次候选计一个预算；纯语法/模型拒绝也计，以防预算绕过。不要求全局最优；宣布minimal=1之前必须完整再扫一遍全部规则，确认没有同指纹有效候选可接纳。max_candidates用完minimal=0，返回最近有效轨迹且再次重放指纹；若最终确认不能重现，返回非零而非发布结果。序列化格式允许规范空白，但不得更改节点身份和依赖。

af_options为非空，max_nodes>0、max_candidates>0、timeout_ms>0；空指针/长度不合法/资源故障函数返回非零并初始化输出。正常运行函数返回0，状态看af_result。结果缓冲由af_free释放。输出参数不得互相或与输入重叠。af_generate支持nodes=1..4096，用文档化固定整数PRNG产生指定节点数的合法可重复轨迹；相同seed/nodes得到同字节。至少四个固定seed的64节点样本合计覆盖全部运算、正负值、绝对值跨2^60、两种div交叉覆盖和非别名输出，不靠跳过越界节点凑足长度；不会随机搜索外部目标。

CLI为`.task-build/alias-fuzz generate SEED N`（轨迹stdout）、`replay FILE`（正常exit0、数值或信号exit2、无效exit3、基础设施/超时exit4）、`minimize IN OUT`（可重放输出已保存exit0，其他非零）。CLI正常模式after_op=NULL，不能用按节点返回固定错误冒充测试回调。新工具仅用标准库/POSIX及本仓源码，无运行时下载。
