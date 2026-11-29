`bash task_support/run.sh baseline` 使用随树CMake构建静态生产库，关闭可选图像/字体库和非通用快速汇编，再运行C API客户端。它检查真实16x16发光三角形与常量背景像素，并输出 .task-build/baseline.ppm。

`bash task_support/run.sh target` 要求新增 task_tests/smith_walk.cpp、include/material/material_smith_conductor.h、src/material/material_smith_conductor.cc 和 examples/smith_walk.c。它强制编译新cc、链接当前生产库，执行C示例和height/scattering/transport三组实际断言，随后联跑基线。示例要在参数目录下写smith.ppm和smith.csv；每次先清理这两份旧输出，失败必须非零退出。C++17/C11编译器与CMake是环境前置，无窗口或在线安装。

新测试包含check.h，以task_cases/task_case_count注册返回int的回调，每例须至少执行一次TASK_CHECK并返回0。方向、连续高度、最终transport weight与预算失败契约以任务描述为准；完成后在这里补充公开API用法。此支架不实现微表面采样。
