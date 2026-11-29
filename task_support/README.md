无窗口编译保留真实 main.c 函数文本及结构声明，不复制其生产算法。extract.sh 列明入口；新增共用辅助函数放 visibility.c 并从 visibility.h 声明。headless.h 暴露 g/model 和原结构体，可安排 Worker.state=WORKER_DONE 来确定性检查真实 check_workers；锁只在这个串行驱动中替代，未模拟线程竞态。draw_chunk 记录坐标，gen_faces 记录上传次数并释放数据。窗口调度、网络、数据库和符号上传被隔离，不代表这些外围功能已运行。原 CMake 构建及生产源码保留。TASK_TARGET/TASK_WITH_VISIBILITY 仅选择是否包含新增头，禁止在生产实现中按它改换逻辑。

api_probe.c 是最小正常调用消费者，不提供连通算法。target 必须包含两个新增生产文件，示例和新测试；每次编译直接从源码产生新可执行文件，不使用对象缓存。示例输出先删除再运行。baseline 的生产网格路径保留在修复后成立的正常输入上。
