# 数学门序列的完整有限契约
本应用执行明确给定的数学模型，不连接量子硬件，不模拟粒子或物理效果。支持1..6个qubit、0..64个有唯一id的gate、最多8个MEASURE。initial是长度等于qubits的0/1串，表示该计算基态。基态索引的最高位是q0，例如2-qubit索引2是10。复数在JSON中为[re,im]，振幅列表按基态索引排列。

H对目标位0/1的一对振幅(a,b)变为((a+b)/sqrt(2),(a-b)/sqrt(2))；X交换；Z将目标位1分量乘-1；S将目标位1分量乘i；CNOT仅在control位1时交换target位的0/1分量，二者必须不同。只有这些酉门可以带if:{bit,equals:0或1}，按当前分支经典记录判断；false则本分支不变，但仍产生此步快照。if读取未定义或已遗忘bit是输入错误，不能当0。

初始只有概率1的分支、经典记录为空。MEASURE无条件测量target的计算基：每个分支为两个结果投影，条件概率p为相应基态振幅模方和；非零投影除正sqrt(p)归一化，新分支的无条件概率为旧分支概率乘p，记录bit为结果。允许覆盖同名经典bit。条件概率<=1e-14的分支可丢弃，其无条件质量累加discardedMass；其余不能省略。FORGET仅删除每个分支指定的经典记录，不执行任何量子门，不合并或相干相加纯态。没有该bit则错误。内部可以保留全部测量历史，输出分支history为按发生顺序的{gate,outcome}数组；丢弃经典记录不抹掉调试历史。本期不要求合并等价分支。

任一步密度矩阵rho[i][j]=sum_b weight_b * psi_b[i] * conjugate(psi_b[j])，不是先把psi相加再外积。每个分支振幅归一化，weight是无条件概率，不因用户选中某个分支而改成1。数值绝对误差1e-12；门序列和正sqrt归一决定展示相位，不额外对分支作相位对齐。

POST /api/run接受{project:项目}，返回{checkpoints:[...]}；快照0是初态，之后每门一个，含after（初态null，其余gate id）、branches、density、discardedMass。branch有weight、amplitudes、classical、history。density是2^n方阵，元素都是复数对。GET /api/project返回项目，POST /api/project校验并保存完整项目，GET /api/export返回可重载项目。非法qubit/门/重复id/读不到的bit等返回422且项目不变。不接受客户端给出的计算缓存作为结果。

样例H+CNOT产生Bell态；MEASURE后是00/11各半；按m对q1做X后为00/10各半；FORGET后仍为混合态，rho[0][2]=0。对照只做H(q0)时00/10概率也各半，但rho[0][2]=0.5。这个差异用来拒绝“遗忘后把振幅重新相加”的错误实现。起点仅只读项目和页面，不含任何门执行器。
