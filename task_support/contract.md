此说明是公开接口与分析模型的一部分。只分析正常合成字节，不执行代码。
新增 include/Zydis/SecretFlow.h，公开以下字段和函数；类型可增加私有辅助字段，但这里的字段与名称保持。

```c
#include <Zydis/Zydis.h>
typedef struct { ZyanUSize begin,end; const ZyanUSize *successors; ZyanUSize successor_count; } ZydisSecretBlock;
typedef struct { ZyanUSize offset; ZyanU64 labels[8]; } ZydisSecretLoad;
typedef struct {
 const ZyanU8 *code; ZyanUSize length;
 const ZydisSecretBlock *blocks; ZyanUSize block_count,entry;
 ZyanU64 gpr[16][8],flags[6];
 const ZydisSecretLoad *loads; ZyanUSize load_count;
} ZydisSecretRequest;
typedef struct { ZyanUSize offset; ZyanU64 gpr[16][8],flags[6],control; } ZydisSecretState;
typedef enum { ZYDIS_SECRET_BRANCH, ZYDIS_SECRET_LOAD_ADDRESS, ZYDIS_SECRET_STORE_ADDRESS } ZydisSecretEventKind;
typedef struct { ZyanUSize offset; ZydisSecretEventKind kind; ZyanU64 labels; } ZydisSecretEvent;
typedef struct { ZydisSecretState *states; ZyanUSize state_count; ZydisSecretEvent *events; ZyanUSize event_count; ZyanUSize error_offset; } ZydisSecretReport;
ZyanStatus ZydisSecretFlowAnalyze(const ZydisSecretRequest*, ZydisSecretReport*);
void ZydisSecretFlowFree(ZydisSecretReport*);
```

来源为64位集合，每一位是调用者赋的秘密编号，零是公开。GPR顺序RAX,RCX,RDX,RBX,RSP,RBP,RSI,RDI,R8…R15，各数组字节低位在前；flags依次CF,PF,AF,ZF,SF,OF。入口flags和GPR来自request，其余块只有经可达前驱传播才能到达。合流按字节/flag并集，以最小不动点为结果，不能把不可达块的默认状态并入。输出states是各可达指令之前的状态，按offset排；events只保留非零labels，按offset/kind排且同键取并集。

块是互不重叠的缓冲区内半开字节范围；编号可重排，successors是编号。所有块各自完整解码，不允许指令跨末端；末指令为直接JMP则一后继，为Jcc则目标及顺序位置两个后继，为RET则零后继，其他末指令一个顺序后继。边必须与机器码的缓冲区相对目标一致，代码虚拟基址视为0。块中间不能有控制转移；每个可达块都必须能到某个RET，RET共同连到仅用于图计算的虚拟出口。拒绝没有出口的可达闭环；允许有出口的循环和不可约图。不承诺常量条件剪枝，Jcc两边都可达。

控制规则采用标准后支配控制依赖：对可达边B→S，如果S不后支配B，沿S的立即后支配链直到B的立即后支配块之前，每个块控制依赖B。若一个块依赖另一个受控分支，间接影响通过控制标签联合传播。分支标签是它实际读取的flags并上该点control。每个块的control为控制它的分支标签并集。普通顺序/无条件跳转不增加控制依赖。即使两侧都写相同常量，也保守保留控制依赖，不做路径关系等价证明。分支标签变大时重新求数据状态直至联合稳定。后支配点的control可以回零，但分支内已经写出的GPR/flags来源仍随值传播。

范围：普通legacy/REX的64位模式GPR MOV、MOVZX、MOVSX、MOVSXD、LEA、ADD、SUB、AND、OR、XOR、CMP、TEST，寄存器CMOVcc和寄存器SETcc，NOP、直接JMP、使用CF/PF/ZF/SF/OF的普通Jcc、RET。MOV支持寄存器/立即数及单个内存操作数，其他算术只支持寄存器/立即数，LEA普通64位base/index寻址。拒绝CALL、间接转移、PUSH/POP、LOOP/JRCXZ、向量、LOCK/REP、FS/GS或32位地址覆盖及其他指令，不能只把目的清为公开。RET是图终点，不模拟隐式栈读取。错误分为参数/图、解码、不支持和内存不足，具体失败status在文档里命名，error_offset给出坏指令；参数错误无法定位时为(ZyanUSize)-1。失败无部分states/events；输入不变，空报告可安全重复Free。

MOV逐字节复制；MOVZX高字节为零，MOVSX/MOVSXD的扩展字节取源最高字节标签。8/16位写只覆盖对应字节（AH覆盖第1字节），32位写清高4字节。各显式目的写入的字节再并入control，32位写的高4字节也并入control：常量清高位仍是控制下发生的写。ADD/SUB每个结果字节取所有输入字节标签并集再并当前control；被修改且已定义的flags先取所有输入字节标签并集，再并该指令的control。CMP按同样公式更新flags但不写GPR。XOR相同寄存器得到公开的数值、公开的已定义flags再并control；其他逻辑运算按对应字节并集，AND立即数的整字节0和OR立即数的整字节255可清该字节的数据标签，不能清control。逻辑CF/OF确定公开再并control，PF/ZF/SF取结果所有字节并集，AF为未定义。若可达指令实际读取未定义flag则明确不支持，不把它作为公开。未修改flags保持；初始flags视为已定义。CMOV每个低位目的字节合并旧目的、源和对应条件flags及control，32位高4字节只含control；SETcc写入字节只取对应条件flags及control。LEA每个结果字节取base/index实际使用字节并集及control，不算内存访问。

每个MOV load的返回值由loads里相同指令offset的labels逐字节定义；未列出的load各字节公开。重复项、非load位置或实际宽度之外的非零标签均拒绝。地址本身的标签不加入load值。内存不建立写后读模型，分析者应给所有load独立标来源；store只观察其地址，不更新loads。地址事件取base/index的来源（RIP及位移公开），另并control；load/store分别报种类。分支事件按分支标签报告。干净地址读秘密值不报地址事件，随后秘密值参与分支才报分支。秘密地址读公开值需报地址事件，而后续公开值的条件保持干净。

新文件 src/SecretControl.c 与 src/SecretFlow.c 必须进入CMake的Zydis目标，公共ABI保持兼容。示例 examples/secret_flow.c 分析一个手写菱形CFG，独立断言分支标签、受控常量导致的后续地址事件和汇合后的control恢复，打印 SECRET_FLOW_DEMO_OK 后正常退出。只创建报告不比对内容不算运行示例。

统一flags规则：每条指令所有被修改且已定义的flags，都先按上述各指令的数据来源公式计算，再并入该指令control，ADD/SUB/CMP也适用；不能只对逻辑运算或XOR应用control。未修改flag保持原状态；未定义flag仍记为未定义，不因control非零就变为已定义，后续读取继续按原规则拒绝。

应覆盖的短例：入口Jcc读取带来源位S的ZF并分成两臂；两臂分别CMP公开的EAX,EAX，再无条件跳到共同后支配块。两次CMP的数据来源均为0，但在受控位置执行，修改的已定义flags均带S。汇合块的control恢复0，ZF仍带S；紧接着读取ZF的Jcc事件必须带S。即使两臂数值相同，这个模型也按既定保守规则保留隐式来源。
