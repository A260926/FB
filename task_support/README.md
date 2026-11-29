用 C99 编译，不下载依赖。`bash task_support/run.sh baseline` 运行原库正常值与恒定hash扫描见证。`bash task_support/run.sh target` 编译新增 tests/flood_guard.c 以及 API 消费者，并运行 examples/flood_demo.c，再跑正常基线。

新增测试不写 main，包含 task_support/check.h，定义 task_cases[] 和 task_case_count；每项包含 group/name/run，run 返回0表示成功，断言使用 TASK_CHECK。三个 group 为 collisions、transition、ownership。每组至少一例且每例至少一个断言；空组、零测试、无断言、提前退出均失败。例程必须真实启用保护并产生40个恒定hash的不同key，检查已切换和count后打印 `protected=1 count=40`。

API: 在 hashmap.h 声明 bool hashmap_set_flood_limit(struct hashmap*, size_t)，bool hashmap_flooded(const struct hashmap*)。前者只接受空表、compare非NULL、1..32767的限额，失败返回false不改变配置，成功启用保护。compare须是与键相等关系一致的严格全序比较。后者报告是否已进入有序后备表示。limit指从理想桶开始的最大1基dib；不能只按比较回调次数计数。
