# 数学门序列的完整有限契约
本应用执行明确给定的数学模型，不连接量子硬件，不模拟粒子或物理效果。支持1..6个qubit、0..64个有唯一id的gate、最多8个MEASURE。initial是长度等于qubits的0/1串，表示该计算基态。基态索引的最高位是q0，例如2-qubit索引2是10。复数在JSON中为[re,im]，振幅列表按基态索引排列。

H对目标位0/1的一对振幅(a,b)变为((a+b)/sqrt(2),(a-b)/sqrt(2))；X交换；Z将目标位1分量乘-1；S将目标位1分量乘i；CNOT仅在control位1时交换target位的0/1分量，二者必须不同。只有这些酉门可以带if:{bit,equals:0或1}，按当前分支经典记录判断；false则本分支不变，但仍产生此步快照。if读取未定义或已遗忘bit是输入错误，不能当0。

初始只有概率1的分支、经典记录为空。MEASURE无条件测量target的计算基：每个分支为两个结果投影，条件概率p为相应基态振幅模方和；非零投影除正sqrt(p)归一化，新分支的无条件概率为旧分支概率乘p，记录bit为结果。允许覆盖同名经典bit。条件概率<=1e-14的分支可丢弃，其无条件质量累加discardedMass；其余不能省略。FORGET仅删除每个分支指定的经典记录，不执行任何量子门，不合并或相干相加纯态。没有该bit则错误。内部可以保留全部测量历史，输出分支history为按发生顺序的{gate,outcome}数组；丢弃经典记录不抹掉调试历史。本期不要求合并等价分支。

任一步密度矩阵rho[i][j]=sum_b weight_b * psi_b[i] * conjugate(psi_b[j])，不是先把psi相加再外积。每个分支振幅归一化，weight是无条件概率，不因用户选中某个分支而改成1。数值绝对误差1e-12；门序列和正sqrt归一决定展示相位，不额外对分支作相位对齐。

POST /api/run接受{project:项目}，返回{checkpoints:[...]}；快照0是初态，之后每门一个，含after（初态null，其余gate id）、branches、density、discardedMass。branch有weight、amplitudes、classical、history。density是2^n方阵，元素都是复数对。GET /api/project返回项目，POST /api/project校验并保存完整项目，GET /api/export返回可重载项目。非法qubit/门/重复id/读不到的bit等返回422且项目不变。不接受客户端给出的计算缓存作为结果。

样例H+CNOT产生Bell态；MEASURE后是00/11各半；按m对q1做X后为00/10各半；FORGET后仍为混合态，rho[0][2]=0。对照只做H(q0)时00/10概率也各半，但rho[0][2]=0.5。这个差异用来拒绝“遗忘后把振幅重新相加”的错误实现。起点仅只读项目和页面，不含任何门执行器。

## 运行与操作说明

### 启动（仅 Go 标准库，无外部服务）
```bash
go run .                 # 默认监听 127.0.0.1:0，启动时打印 APP_URL
APP_ADDR=127.0.0.1:8080 go run .
```
持久化文件默认是工作目录下的 `data/project.json`，可用 `APP_DATA_FILE=/path/project.json` 覆盖；文件缺失或无法解析时回退到内置 `fixtures/project.json`。保存采用临时文件 + 原子 rename，校验失败时已保存项目保持不变。

### HTTP 接口
- `GET /api/project`：当前项目（线路原文，不含任何计算缓存）。
- `POST /api/project`：严格校验后保存完整项目；未知字段、非法门、重复 id、读不到的 bit 等一律 `422` 且项目不变。
- `GET /api/export`：返回可重新导入的项目 JSON（带下载文件名）。
- `POST /api/run`：入参 `{"project": 项目}`，返回 `{"checkpoints":[...]}`；快照 0 是初态（`after=null`），之后每门一个快照。服务端不接受也不依赖客户端给出的计算结果。

### 页面操作
- 左侧编辑项目 id、qubit 数（1..6）、初态 0/1 串（q0 为最高位），以及门序列。
- 每个门卡片可改稳定 id、操作、目标位、CNOT 控制位、MEASURE/FORGET 的经典 bit 名；酉门可勾选经典 `if` 并填写 `bit` 与 `equals`。可用 ↑/↓ 移动、在其后插入、删除；底部可把新门加到末尾。
- 任何编辑都会防抖触发一次真实 `/api/run`；校验失败时顶部显示带具体门 id 的错误，并保留上一次成功快照，绝不显示编造的后续状态。
- 右侧“逐门调试光标”选择任一步（含初态）。该步列出**全部非零概率分支**：无条件权重、归一化复振幅、当前经典记录、有序测量历史、累计 discardedMass。
- 点选某个分支只改变查看对象；其权重始终是无条件概率，不会被改成 1。密度矩阵始终由该步**所有分支**按权重的外积和计算，与选中哪个分支无关。
- 光标停在带 `if` 的门时，门卡片逐分支标注“条件成立→执行”或“条件不满足→跳过（本分支此步不变）”；被跳过的门仍产生自己的快照。
- 底部并排展示混态（测量+FORGET，ρ[0][2]=0）与同概率纯态（只做 H(q0)，ρ[0][2]=0.5），数据均来自两次真实执行。
- “保存线路”写回服务端；“导出 JSON / 导入 JSON”保留门顺序、经典条件与 bit 名称。重开后恢复的是线路原文与稳定门 id，客户端缓存的计算结果从不作为权威输入。

### 测试
```bash
go test -count=1 -v . -run '^TestEditor(Target|RoundTrip|Failure|Integration)$'
node --test tests/editor.test.mjs   # 需要允许本地端口绑定（启动真实 HTTP 服务）
bash sanity/target.sh               # 串联 Go 测试、Node 测试与固定消费者
```
受限沙盒若禁止 `bind`（报 `operation not permitted`），Node/消费者里需要真实监听的部分无法在该环境运行，请在允许本地端口绑定的环境执行；Go 侧用 `httptest` 内存调用的测试不受影响。
