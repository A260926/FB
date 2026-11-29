# 单 hart 代码补丁协议模型

这是离线逆向与缺同步检测的保守协议模型，不预测某个真实CPU的cache行为，不执行输入机器码，不包含其他hart、DMA、异常或操作系统缓存维护。唯一可访问存储是传入的整个小镜像；寄存器与内存都在分析状态中。报告 Hazard 表示这个模型允许到达未同步取指，不表示真实CPU必定执行某个旧字节。

## 公开接口
新增 analysis/fence_audit.h 和 analysis/fence_audit.cpp，C++17 namespace rvaudit。enum class Status {Clean,Hazard,Incomplete,Invalid}; struct Report 含 Status status；size_t fetch_offset,store_offset,byte_offset,explored；uint8_t instruction_byte,data_byte；std::vector<size_t> path；std::string reason。Report analyze(const std::vector<uint8_t>& image,uint64_t base,size_t entry,size_t max_states)。entry/path/三个位置都以镜像起点的字节偏移计，base是运行时虚拟起址。结果独立拥有存储。非Hazard时三个位置=image.size()、两个字节=0，path可用于解释Incomplete，Clean时path为空。reason给出具体未决原因，Clean为空。

image为2至256个字节、长度为偶数，base为偶数且base+size不溢出，entry为镜像内偶数偏移，max_states为1至200000；不合法返回Invalid。初始x0=0，其余寄存器未知；数据视图D和取指视图I都等于image。输入一直只读。

在原src/riscv-disas.h/.c增加C接口 int rv_decode64_bounded(const uint8_t *bytes,size_t available,uint64_t pc,rv_decode *out,size_t *length)。支持RV64的16/32位编码：成功返回0，给出原长度、PC、inst和pseudo提升前、decompress后的规范字段；参数无效=-1，截断=-2，非法或其他长度=-3。失败时out/length不改。只在验证可读长度后用原inst_fetch；opcode/operand/compressed解码必须与原disasm_inst共用生产逻辑，不能解析汇编文本或复制一份位域表。原文本接口的其他ISA用法继续兼容。头文件须直接供C和C++包含，并为这个C接口提供正确的C linkage；不能依赖调用方把整个头包在 extern "C" 中。固定的 checks/decode_api_consumer.c 和 .cpp 会分别由C/C++编译器编译，只链接由C编译器生成的 src/riscv-disas.c 对象；实际调用该接口核对16/32位指令的长度、PC、原始字、规范操作数，以及1字节/3字节短缓冲返回-2且整个out对象与length不变。这两个消费者是target的必经步骤，独立于分析器自带测试。

## 状态与取指
一个分析状态包含PC、32个寄存器的常量/未知、完整D、完整I，以及每个D!=I字节最近一次store的指令偏移。未知单独表示，不能用0代替。相同PC但寄存器、两份视图或脏来源不同，不能合成一个状态或互相清脏。语义相同的完整状态可以去重，已走过的path不是语义状态的一部分。

从I按当前PC取指，先有界确定可见长度，再比较恰好这些字节的D与I。任一字节不同就停止这条路径，Hazard给出最小字节偏移、I和D字节、该字节最近store位置，以及包含此次取指的从入口开始的指令偏移路径。预取但不属于最终长度的字节不参与。没有差异才解释这条指令。取指越界、奇地址、非法/不支持指令是Incomplete，不能当正常结束。

store先校验完整目标范围和已知值，再按小端更新D的1/2/4/8字节。每个字节若新D==I则清除其脏来源，否则来源设为这次store；写相同的脏值仍更新最后来源。FENCE.I执行后I=D，清除全部脏来源；普通FENCE保持两个视图和来源。当前指令已经从旧I取完之后才有这些副作用，自写当前指令不追溯修改本次取指。后继必须用新状态的I重新确定长度，不能把同一PC的旧解码缓存当作永久边界。未知store地址/值或镜像外load/store标记Incomplete，发生之前不改本状态。

## 指令子集与搜索
支持LUI、AUIPC、ADDI、ADD、SUB、ANDI、ORI、XORI、SLLI、SRLI；LB/LBU/LH/LHU/LW/LWU/LD，SB/SH/SW/SD；BEQ/BNE/BLTU/BGEU，JAL、JALR，FENCE、FENCE.I、EBREAK，及原解压器能归一到这些形式的C指令。EBREAK正常终止当前路径。别的指令Incomplete并停止这一路；不做外部调用或宿主访存。所有算术按64位无符号模运算；LUI将32位U立即数符号扩展，AUIPC加当前实际PC，立即数先符号扩展；load从D读，按对应宽度有符号/无符号扩展，允许未对齐读取和写入。x0始终为0。操作数未知则普通算术结果未知，load地址未知则该路径Incomplete；两个操作数引用同一寄存器时保留该身份，BEQ/BNE必相等/不等与否能直接决定，BLTU/BGEU同寄存器同理。

已知比较按真实无符号/相等条件只走一边，未知比较两边都走，不做额外关系细化。JAL先按旧状态得到目标再写link=pc+当前长度；JALR同样先读旧rs1，target=(rs1+sext(imm))&~1，再写link，rs1未知则Incomplete。显式计算出的PC不在镜像内是Incomplete；不把某个ret或离开镜像猜成正常终止。

完整状态按BFS探索，同一父状态的后继按目标偏移升序入队。报告最少取指条数的Hazard路径，同长度按完整偏移序列字典序取最小。没有Hazard且全部可达状态处理完、无未决路径才是Clean；无Hazard但出现未决就是Incomplete。可保留最先遇到的未决原因。max_states限制累计接纳的不同完整状态数（初始状态也计入）；需要接纳第max_states+1个状态就立即Incomplete/state_budget，不能删掉该分支后报Clean。去重不消耗新名额，explored报告已经处理的状态数。循环通过完整状态去重或明确额度中止，不靠墙钟超时判定。不同调用之间不留状态。

## 文件与调用
新增tests/coherence_cases.cpp，通过task_support/check.h的task_cases/task_case_count/TASK_CHECK注册visibility、versions、search三组，不定义main。新增examples/fence_audit.cpp接受一个原始镜像路径，以base=0x1000/entry=0/max_states=10000调用同一API。Hazard打印 FENCE_AUDIT status=Hazard fetch=24 store=12 byte=24 path=0,4,8,12,16,20,24（只对所附unsynced例子要求这个输出），Clean打印 FENCE_AUDIT status=Clean；其他状态说明原因并返回非零。Hazard/Clean例程均返回0。生产模块加入原CMake库构建；task_support会把analysis/*.cpp实际编入静态库，不能只编测试。
