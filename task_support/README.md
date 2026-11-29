用 bash task_support/run.sh baseline 运行原 Earcut 面积基线。新实现后运行 bash task_support/run.sh target。
checks/spherical.cpp 包含 task_support/check.h，导出 task_cases/task_case_count，注册 surface、texture、limits 三组 int 用例，返回0为成功；数值断言用 TASK_CHECK，不写main、不跳过用例。声明在 include/mapbox/spherical.hpp，实现新增 src/spherical.cpp。示例新增 examples/spherical.cpp，argv[1]指定OBJ路径，包含v/vt/f并检查写出状态。支架会链接公开API消费者、新模块、三组测试和示例，随后重跑旧基线。
