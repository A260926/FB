# 本地运行入口

`bash task_support/run.sh baseline` 构建随附生产源码，编码5张64×64非灰色运动帧，再解码并逐字节核对编码重建。只需C++11编译器、CMake、线程库，不下载依赖。

`bash task_support/run.sh target` 强制包含新头并实际链接新增联合色度核心，运行固定公开API消费者、新例程、独立例程产物解码器和分组测试。新增测试包含`task_support/check.h`，不要定义main，用`task_cases`和`task_case_count`注册Arithmetic、Decision、Reference三组，每组至少一个有TASK_CHECK断言的函数；返回0表示该用例成功。缺文件、零用例、零断言、提前退出都失败。

新增头需声明命名空间xvc中的两个非内联函数：`void JointChromaForward(int u,int v,int *a,int *b)`和`void JointChromaInverse(int a,int b,int *u,int *v)`，它们是实际生产整数lifting核心。新setter声明位于原xvcenc.h并导出，返回现有错误码。

例程接收两个路径，生成5帧64×64的8-bit I420非灰色运动画面，第一文件按每个NAL先写本机uint32_t长度、再写NAL字节，第二文件写对应显示序紧凑YUV重建；该记录封装仅用于离线例程，不改变codec中的NAL格式。例程必须调用新setter。

现有task_support为运行支架，保留这些检查。
