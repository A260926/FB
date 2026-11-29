baseline模式只运行原生产加载、稀疏Shape读取和三角化。target模式编译新增src/ofbx_morph.cpp，链接公开API消费者、新测试及示例，然后运行旧基线。
checks/progressive.cpp 包含 task_support/check.h，导出 task_cases/task_case_count，注册events、deformation、ownership三组int回调，用TASK_CHECK记录真实数值断言，不写main。examples/progressive.cpp从公开fixture实际加载、编译和重建一帧，argv[1]指定OBJ路径，必须检查写出状态。实现及新增材料用C++17。src/libdeflate.c按C99编译，是同commit随附的1.18 MIT源码，不走上游CMake的在线FetchContent。
