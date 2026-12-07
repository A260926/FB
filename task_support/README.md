运行 `bash task_support/run.sh baseline` 检查既有 XML 生产路径。未来运行入口是 `bash task_support/run.sh target`。

新增 tests/entity_boundary_contract.c，include "task_support/check.h"，导出 `const struct task_case task_cases[]` 及 `const size_t task_case_count`。每项包含 group、name、返回 int 的 run 函数；成功返回 0，使用 TASK_CHECK(expr) 断言。internal、external、resume 每组至少一个有效用例与一个真实断言。固定 driver 记录完成组并拒绝零用例、提前退出和无断言。不得删除或跳过检查组。

internal 检查实际展开、同名重复、跳过与无关引用的排除；external 检查深度继承、子处理器独立设置和兄弟回退；resume 检查暂停、恢复、错误及 reset。消费者 examples/entity_audit.c 为已有应用程序，直接链接新公开 API，正常和拒绝场景由固定运行脚本启动；不依赖新增测试打印的结果。

默认依赖 C99 编译器、CMake、Bash 与系统 C 运行库。外部实体使用内存目录，不访问主机文件和网络。边界接口尚未提供，实现前 target 应失败。
