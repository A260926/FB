`bash task_support/run.sh baseline` 构建随包 SQLite 和真实输入引擎，生成系统字典并执行 baseline/main.c。

`bash task_support/run.sh target` 要求新增 tests/learning_contract.c 和 examples/confirmed_learning.c，执行新增测试、固定 InputHost 消费者和示例。

测试文件包含 task_support/check.h，导出非空 task_cases 数组与 task_case_count。每个 task_case 为 `{group,name,run}`，run 返回 0 表示通过，断言使用 TASK_CHECK。三个 group 名为 composition、receipts、storage，每组至少一个 case 和有效检查；不提供可跳过协议。

测试需自行创建独立 SQLite 文件，避免与其他测试共用数据库。测试从源码根目录启动，可用 .task-build/build/dictionary 系统词库、.task-build/ 下的临时数据库。必要内部结构在 include/internal，SQLite 接口及实现随包。

固定消费者通过 app/input_host.c 驱动真实 ChewingContext；新增测试不能替代此调用链。它核对选择后取消不学习、两个同库 ctx 的乱序回执及频率、Reset 后拒绝和前缀确认、第二项写入失败回滚与重试。故障由真实 SQLite BEFORE INSERT trigger 的计数器产生。

示例也从源码根目录运行，在 reports/ 下创建自己的数据库。编译时自动带入 example_probe.h 包装 chewing_ack_learning 的真实调用并检查成功接受和拒绝；退出时打印 EXAMPLE_DECISIONS_COMPLETE。示例自身还需输出 accepted=測試 和 rejected-learning=0。
