共同会议建议
===============

运行环境是 Go 1.22+，只用标准库和根目录的 rrule-go 源码。`go run ./cmd/agenda` 在 127.0.0.1:8080 打开当前日程页面。Catalog 从 fixtures/catalog.json 读取且请求期间不变；生产代码是 app.Load、Catalog.Agenda、app.Handler，普通日程必须保留。支持时间精度为整分钟，UTC 时间使用 RFC3339 的 Z 形式；内置 time/tzdata，不借用机器的默认时区。

增加 POST /api/suggestions，JSON 输入：

```json
{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}
```

成功 200，Content-Type application/json，返回数组，项为 `{"start":"...Z","end":"...Z","place":"A"}`。上例依 fixtures/catalog.json 恰好返回 13:30—14:00、14:00—14:30 两项。from/to 是半开查询范围，候选必须完整位于其中；必须非空且最多七个真实日（168 小时）。minutes 是1—240整数，stepMinutes 只能15/30/60；people 非空、无重复且全部存在，place 为目录出现的场地或转换表键/值，organizerZone 必须可加载。非 POST 返回405；非法输入、未知字段、多个JSON值、秒非零、范围/人/场地/时区无效返回400，不返回部分结果。空结果返回 []。

候选开始点的当地小时×60+分钟必须被 stepMinutes 整除，不能直接拿 UTC 起点按步长跳过不对齐的当地网格。秋季重复小时两次出现分别是两个真实候选；没有出现的当地时刻不会生成。结束为开始加 minutes 个真实分钟。每个真实分钟的整个一分钟区间都须在每位参与者工作窗内，周工作窗可以重叠，按并集理解。WorkWindow.Day 为周日0至周六6，Start/End 是 HH:MM；End 早于 Start 表示延续到次日，不支持相同起止，00:00 是合法端点。跨午夜窗以开始日归属；用当地墙钟判断每个真实分钟的所属，不把工作窗的墙钟长度当作 UTC 时长。对纽约 2025-11-02 周日00:00—04:00工作窗、无会议、step=30、minutes=30，范围05:00Z—07:00Z应有05:00、05:30、06:00、06:30四个开始点（两轮01点），均保留。

循环会议时长为真实分钟，RDATE/EXDATE 以现有 Set 语义展开；一个候选与任一忙碌区间有正长度交集就不合法，首尾相接不是交集。不能只取开始时间落在查询窗内的会议。转场只看该参与者候选前结束时刻最大的会议和候选后开始时刻最小的会议；同一极值的多个会议全检查。前一场的场地→候选场地和候选场地→后一场的分钟数分别生效，间隙不小于分钟数就允许。相同场地恒为0，不需查表；其他方向表中缺项即无法衔接。没有前一场/后一场时，相应方向没有约束。Catalog 转换分钟数至多180，会议时长至多1440，因此足够远的会议不必无限展开，但紧邻窗口边界的会议必须考虑。重叠的旧会议不合并成丢失场地的区间；并列边界全部满足。

反例：A场地会议到13:30Z结束，13:30Z在A再开30分钟允许；改在B须等到13:50Z。若后一场14:30Z在A开始，B→A=35，则14:00—14:30在B不合法。仅查看13:30之后开始的旧会议会漏掉第一条限制；把忙碌统一扩大35分钟会误杀第一条同场地候选。新增回归要同时覆盖这两种错误实现。

新增 `app/suggestions_test.go` 包名 app 或 app_test 均可，三组 TestSuggestionWindows、TestSuggestionTravel、TestSuggestionHTTP 均须调用 `taskcheck.Run(t, func(c *taskcheck.C){ ... c.Check(condition,"message") ... })`，导入 `github.com/teambition/rrule-go/task_support/taskcheck`。允许更多测试；必须真实执行内容断言，零断言、Skip、异常/提前退出不能通过。固定 consumer 使用 app.Handler 经 httptest 发请求检查结果，不能换成另一个测试版 handler。

`examples/suggestions/main.go` 用 net/http 把上面 alice+bob 的 JSON POST 到环境变量 `SUGGESTIONS_URL` 指定的完整 URL，检查 HTTP 状态，把服务端实际返回的数组写入 output/suggestions.json，再打印一行说明。未设置该变量时连接普通服务的 `http://127.0.0.1:8080/api/suggestions`；目录由服务端读取，示例不再另算候选。

`bash task_support/run.sh target` 执行新增三组与固定消费者、普通基线，再编译示例并交给固定 `task_support/taskdemo` 驱动。驱动需要本机 loopback 监听能力，使用真实 app.Handler 启动临时 HTTP 服务、传入 SUGGESTIONS_URL，并在每轮前清理 output。先在原目录中给 alice 增加一场 A 场地 2025-03-10T13:30Z 起30分钟的临时会议，此时必须仅返回14:00—14:30；再用未改动的原目录，恢复上面的两项，最终 output/suggestions.json 保留这两项。每轮示例都必须真实发出一次指定 POST；驱动观察请求和生产响应，核对输出与该轮响应一致，再核对精确时刻。未发请求、写死原结果、沿用旧文件、空文件或进程失败都不能通过。驱动本身不实现共同候选计算。

页面增加参与者、场地、时区、网格和时长选择，提交到同一接口并显示UTC端点与组织者本地时刻；客户端不另算一套建议算法。
