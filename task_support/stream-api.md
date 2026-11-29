# PT事件分片入口

config通过pt_config_init初始化，begin/end忽略（可NULL）；仅接受默认flags、零errata，复制其余公开时钟参数，不保留外部指针。新流从完整PSB起点开始，不做噪声搜索或丢包自动重同步。允许空流直接final；其他非空流必须PSB开头。支持PAD、PSB、PSBEND、TIP、TIP.PGE、TIP.PGD、FUP、TNT-8/64、MODE.EXEC、MODE.TSX、TSC。支持这些包本来合法的全部IP压缩形式；其他可识别包返回-pte_bad_opc，不静默跳过。不增加CPU errata、MTC/CYC校准或指令流恢复。

step参数依次为decoder、bytes、size、final、used、events、capacity、produced。used/produced必须非空，final为0或1；size>0时bytes非空，capacity>0时events非空，范围实际可读写。输出不与输入或decoder重叠由调用者保证。参数错误-pte_invalid，*used=*produced=0且decoder不变。final作用于本次bytes的末尾；若因背压只消费前缀，调用方将余下部分再次传入并保留final=1。已消费bytes不可被再次传入，未消费的也不能被内部偷偷保留。

返回非负枚举：more表示当前输入已消费并等待更多输入；output_full表示需要输出空间或排空当前事件，可能used<size；done表示最终结束且所有事件已排空。capacity=0可只排查状态，不得为了制造进展无限吸收输入或提交将产生无法暂存事件的包。每次调用只写produced条记录，不改输出尾部；*used不超过size、*produced不超过capacity。不存在整段的原子回滚要求：发生结构错误时，先前已经完整生成的事件可以返回，但当前残包不提交；错误为负pte码并保持粘滞，后续合法step返回同一码且不再推进。reset清除所有残包、IP、时钟、阶段、事件及统计，重新等PSB。free(NULL)允许。

结束时如果只剩恰好处理完的合法流，返回done；残包、PSB+缺PSBEND、还有缺少绑定包的事件返回-pte_bad_packet，不能用done吞掉。结束处如果仍有可输出事件，先排空，必要时output_full，下次空输入final=1继续。done以后仅接受空final=1，重复done不增加任何计数；其他输入-pte_bad_context且不改变完成状态。遇到不合法上下文沿用-pte_bad_context，非法包编码-pte_bad_packet。

输出逐字段等价于旧pt_evt入口在完整同流上的结果，忽略未使用union字段及padding，不以memcmp整个struct作为唯一依据。PSB+状态更新、MODE.TSX的FUP绑定、MODE.EXEC的TIP/FUP绑定、压缩IP基准、TNT payload、事件has_tsc/tsc/ip_suppressed均按上游规则。按本版本原生队列容量处理，没有新增无界队列。完整包只提交一次；PSB+需要持久阶段，不能在下一次缺字节时重复初始化或重放已提交头部。旧调用路径和新路径共享核心绑定逻辑，不能复制一份不完整规则。

get_stats返回accepted_bytes（累计used）、committed_packets（每个完整消费的包一次，含PAD/PSB/PSBEND）、emitted_events（累计produced）、retained_raw和peak_retained_raw（未完成原始包字节）。内部最多32原始字节，完整事件结构和固定状态不计入原始字节，但不能把整流编码成另一种无界存储绕过限制。时间值来自真实pt_time处理，不造固定结果。记录每包提交的位置应使用累计流偏移而非scratch绝对地址，以免指针在换片后失效。get_stats空参数-pte_invalid，其他0。reset成功0，alloc失败NULL。

测试只能编码/解码合成PT，不执行机器码、不接硬件。可用pt_enc_next造正常流，但必须另留小型手工编码或独立事件预期，避免编解码自洽掩盖错位。流式输出也与一次输入的新入口比较，旧入口不是唯一oracle。
