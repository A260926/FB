动态写入审计接口

新增公开 Go 类型（可以扩充字段）：
```go
type WriteAuditLimits struct { MaxTableBytes, MaxWrites uint64 }
type WriteOrigin struct { Tag int64; DynamicOffset, TableVA, Entry, FileOffset uint64; Bit uint8 }
type WritePiece struct { Start, End uint64; Load int; FileOffset uint64; Zero bool; Flags elf.ProgFlag }
type WriteRecord struct { ID, Target, Size uint64; Known bool; Type uint32; Origins []WriteOrigin; Pieces []WritePiece; Issues []string }
type WriteConflict struct { A, B, Start, End uint64 }
type WriteAudit struct { Writes []WriteRecord; Conflicts []WriteConflict }
func AuditELFWrites(File, WriteAuditLimits) (WriteAudit, error)
```

只支持 ELFCLASS64/ELFDATA2LSB/EM_X86_64 的 ET_EXEC/ET_DYN，通过已有 AsDebugElf 取得程序头，不修改原始对象，不使用节名或节头作动态表证据。需要恰好一个 PT_DYNAMIC；没有它返回空报告，多于一个返回错误。动态记录为16字节、在其 Filesz 内遇到 DT_NULL 停止。忽略与审计无关的标签，不读取外部文件。已知标签的重复值一致可接受，冲突值返回错误。

范围为 DT_RELA/DT_RELASZ/DT_RELAENT(24)，DT_JMPREL/DT_PLTRELSZ/DT_PLTREL(必须DT_RELA)，DT_RELR(36)/DT_RELRSZ(35)/DT_RELRENT(37，必须8)。一组缺必要标签、表长不整项、动态表或表字节不可读、地址/大小加法溢出均返回错误；DT_REL 非空返回 unsupported error。读取表使用PT_LOAD的VA到文件位置映射，跨片映射须逐片读取，每字节必须有唯一物理文件来源，零填充不是表字节，不能从宿主内存取指针。两个重叠PT_LOAD若映到完全相同原文件位置可以读表，若不同则错误。PT_LOAD的Filesz>Memsz或字段范围溢出是结构错误。

每个RELA记录保留r_offset、r_type和原文件记录位置；不求符号地址或计算写入值。支持R_X86_64_NONE(0)不产生写入，64(1)、GLOB_DAT(6)、JUMP_SLOT(7)、RELATIVE(8)、IRELATIVE(37)为8字节，PC32(2)、PLT32(4)、32(10)、32S(11)为4字节，16(12)/PC16(13)为2字节，8(14)/PC8(15)为1字节；其他类型包括COPY标为Known=false、Size=0，Issues含unknown-width，不能从现有表中COPY的0宽度推成没有写入。

同一物理RELA记录经RELA与JMPREL引用只算一个WriteRecord，Origins全部保留：Tag是引用它的地址标签，DynamicOffset是该标签所在的原文件偏移，TableVA是这份表的起点，Entry为表内下标，FileOffset为这条RELA记录首字节位置。重复动态标签也各自保留来源。不同物理位置即使内容完全一样也不能去重；跨表解释同一字节为不同编码或不相同记录边界返回结构错误。RELR地址项必须8对齐且为偶数，产生8字节写入，后置cursor推进8；奇数位图的bit1..63分别覆盖cursor+(bit-1)*8，随后cursor推进63*8，包括空位图。首项位图、游标溢出等返回错误。每个展开写入身份为RELR表项原文件偏移加Bit，直接项Bit=0，Origin保留原表项偏移及位号，Type为8；同一个RELR物理表项被多个相同表声明引用，按这个身份归并来源。

Writes先按身份类型(RELA在前)、原文件偏移、Bit排序再赋连续ID从0开始。Origins按DynamicOffset、TableVA、Entry、Bit排序并保留不同来源。已知写入的半开区间两两有交集就产生一个Conflict，A<B，Start=max起点，End=min右端；相邻不算交集，同一身份自身不产生冲突。不根据addend/类型/相同结果假定两个独立写入可互换。记录目标加宽溢出保留记录但Issues含target-overflow，不生成区间。未知宽度记录也不参加冲突运算，其存在不能被描述成无风险。

每个有效写入区间按所有PT_LOAD起止与文件/零填充边界拆片，Pieces记录各候选段编号（程序头原下标）、交集、权限及首字节文件位置；Zero=true时FileOffset=0。结果按Start、End、Load排序。完全无覆盖或局部缺口记录unmapped；同一片有不同文件来源、文件/零填充来源冲突或不同权限时记录ambiguous；无W的候选片记录non-writable，带X记录executable。完全相同映射的重复段保留来源但不算ambiguous。Issues为排序去重的上述稳定字符串。这里是保守静态审计，不模拟特定OS覆盖次序、页粒度、RELRO或重定位执行后的值。

MaxTableBytes、MaxWrites必须为正，前者限制所有不同物理表字节并集的大小（动态区和重定位表计入，别名不重复计），后者限制规范化后的写入数，RELR展开也计入。超限返回error及空WriteAudit，不能分配声明的整个虚拟Memsz；空BSS可非常大。底层短读通过error传播。失败不发布半成品；成功报告不借用文件/对象内可变缓存，关闭后仍可读取。
