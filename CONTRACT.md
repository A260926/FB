POST /api/plan body={} 返回 {totalSwitchToggles:整数,phases:[{id,drive:[边ID...],sense:[边ID...],open:[边ID...],close:[边ID...]}]}；p1从全开到{r1,r2,r3,r4}花4次，p2变为{r1,r3,r5,r6}花4次，总8次。open/close按相邻闭合集差，按ID排序。JSON fixture根voltage可由相位voltage覆盖。PUT /api/graph 传完整新fixture，合法后整体替换，否则HTTP400且不变；GET /api/graph读当前图。无解HTTP200返回{unsatisfiable:true,phase:最早无可延展前缀的相位ID,witness:{constraint:方向/电压/互斥/双路分离之一,nodes:[...],edges:[...]}}，不得返回部分phases。NewHandler接收初始化JSON，错误JSON在HTTP接口显式返回400。

输入的provenance明确标为人工构造的公开合成输入，数值与约束为产品内部示例，不声称来自行业标准。
入口：实现 app.NewHandler(input []byte) http.Handler，并提供 cmd/app 本地Web服务与可交互原生JS页面。保留 /input 只读原材料入口。目标用 bash task_support/run.sh，先运行新增app/task_cases_test.go中TestTaskNormal、TestTaskInteraction、TestTaskFailure（使用task_support/taskcheck.Run和c.Check），再运行不可由自写测试替代的公开HTTP消费者并构建cmd/app。
