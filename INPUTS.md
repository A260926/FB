# 乐谱排练路线的公开有限模型

这是原创归一结构，不是MusicXML读取器，也不推断出版社省略的标记。measures是1..16项的顺序数组，每项{id,label}，id为唯一非空ASCII标识，label是显示文字、不决定执行。边界0在第一小节前，边界N在最后一小节后，小节i占[i,i+1)。repeats有0..4项{id,start,end,times,endings}，0<=start<end<=N、times=2或3。id唯一；区间相离或真包含，完全相同或交叉重叠invalid；深度最多2。同起点或同终点的真包含允许，共享边界的相离段允许。

ending={start,end,passes}，范围是所属repeat的子区间，passes是1..times的非空去重整数数组。一个repeat内endings不重叠；不落在任何ending的小节每遍都演奏。任何ending与所属repeat内的其他repeat区间有非空交集则invalid，因此不会略过一段内反复的起止边界。这里把所有房子归一到同一反复区间内，而不是照搬出版谱面中不同的反复线画法。每遍是否发生由当前栈全部所属段的房子共同过滤。

执行游标是边界p。先由内到外处理end=p的活动反复：若pass<times则pass+1并回到该段start，保留该帧，不再处理p处其他关闭/开启；否则弹出并继续处理同边界外层。关闭全部完成后，按外到内开启start=p且不活动的段，pass=1；从反复回跳到start时保留已活动帧，但新重入的内段从1开始。然后判断小节p是否属于不含当前pass的房子：若是只产生ending-skip transition并令p+1，不产生occurrence、不执行该小节navigation；边界事件仍照常处理。否则产生occurrence，执行该小节navigation，若没有跳转/停止则p+1。p=N在处理完关闭动作后才自然结束。

segno/coda是名字到小节起始边界的对象（范围0..N-1，名字全局唯一）；不得把目标放到任何repeat严格内部。navigation按measureId给可选单个指令：{kind:'dc',al:'none'|'fine'|'coda'}、{kind:'ds',target:segnoName,al:...}、{kind:'toCoda',target:codaName}或{kind:'fine'}。整份文档至多一个dc/ds、一个toCoda、一个fine；al=fine必须有fine，al=coda必须有toCoda及其coda目标。ds的目标须在自身小节之前；toCoda目标须在自身小节之后。所有定义/引用必须存在，即便指令在当前路线不会执行，也要校验。

模式初始none、导航未用。dc/ds在其小节第一次实际发生后立刻跳转（优先于下一边界的repeat关闭），清空反复栈、置afterJump=true和al模式；之后同指令仍是谱面标记，不再跳。mode=coda时toCoda才跳转，清空栈并把mode变成none，不能再次跳Coda；mode=fine时fine才终止。mode不相符的fine/toCoda不执行。coda跳转不重置afterJump，也不重新授权dc/ds。自然走到N即正常结束，不要求一定执行Fine。

repeatsAfterJump只能ignore或replay，跳转前两者相同。afterJump且ignore时不推入任何反复帧、不开启回跳，所有ending按其owner.times作最终遍过滤；replay仍按正常结构重入，清掉的是跳转前帧而不是永久禁用反复。忽略策略不把所有房子都演奏。新路线从初始状态重算，不继承上次编译的used导航或遍数。

compileRoadmap成功status='ok'，stoppedBy='end'或'fine'；invalid则occurrences/transitions为空、stoppedBy=null且errors给字段位置。maxOccurrences是1..512整数；只有下一次发生会超预算时返回limit和恰好预算长的前缀、stoppedBy=null及预算错误，不能把截断当完整路线；最后一次恰好等于预算且随后正常结束仍是ok。范围最多16小节/4反复/深度2/次数3，只有一次DC/DS和一次Coda激活，结构有界，不使用随机或无限自动续算。

occurrence={id,measureId,visit,passPath,reason}，visit是该小节在本次路线的第几次实际发生，id精确为measureId+'#'+visit；passPath=[{repeatId,pass}]按外到内，ignore余程为空栈。reason是start/linear/repeat/dc/ds/coda；非线性边之后遇到被略过小节时，该原因保留至下一次实际发生，其他线性进入为linear。transitions记录repeat-enter/repeat-back/repeat-exit/ending-skip/dc/ds/coda/fine，每项至少有kind、at（已有occurrence数）、from、to（边界或停止时null）、repeatId/pass（适用时）；它不替代occurrences，页面解释须来源于同次编译。

样例前8次为m1,m2,m3,m1,m2,m4,m5,m6；此时D.S.回Segno S，ignore模式下m1,m2后激活To Coda，接m5,m6，故完整12次。把m2导航去掉、m6改ds al=none时ignore完整13次、replay完整16次。嵌套和相邻反复的小样例在固定消费者公开，不含算法实现。输入baseline只读取合成数据，未来taskcheck才要求真正新API、页面与HTTP行为。
