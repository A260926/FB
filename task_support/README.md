内存协议回放支架

bash task_support/run.sh baseline 编译真实生产单元并运行默认配置的收帧对照。
bash task_support/run.sh target 编译固定API消费者、新增回归与例程；tests/frame_deadline_cases.c 和 examples/frame_deadline_demo.c 待实现。

replay.h 提供字节/单调毫秒时间/内存连接。replay_feed 每批字节指定可读时间，replay_time 只能前进；waitReady 根据数据到达或传入的超时推进虚拟时间。replay_eof_at 设置保底EOF，防止worker无限运行。replay_use 选择下一次主站建连的内存socket；replay_accept 排入下一次从站tick接收的socket。关闭仅标记，由测试在库销毁后调用 replay_free。

库内线程和信号量使用操作系统后端；为了确定性检验实际主站worker循环，可直接调用 replay_master_worker，函数体直接来自生产源文件，测试安排EOF后在当前线程执行。所有回放串行执行，不模拟线程数据竞争。CONFIG_CS104_MAX_CLIENT_CONNECTIONS=4，TLS关闭。真实I/S/U处理、队列、定时器和插件代码正常编译，没有替换协议层函数。

新增C回归导出 task_cases 和 task_case_count，用 task_support/check.h 中的 TASK_CHECK 注册 origin、expiry、drivers、reuse；每组至少执行一个真实断言，退出后由固定driver确认组完成。例程应写 frame-deadline.txt 两行 delivered=1 和 expired=1，数值来自真实回放结果并自行断言。
