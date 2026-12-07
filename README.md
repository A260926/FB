桌面编辑器输入宿主的最小集成。app/input_host.c 用真实 libchewing 处理按键，把非空 commit buffer 送入宿主回调。baseline 的宿主只记录提交，模拟文档拒绝插入；初始引擎仍按原有方式立即学习。

生产源码、系统字典文本和 SQLite 来自 chewing/libchewing v0.5.1。src/、include/、data/ 以及 thirdparty/sqlite-amalgamation/ 的文件未修改。COPYING 为 LGPL 2.1；SQLite 文件声明为公有领域。upstream/ 保留原构建文件和上游 README，test/ 保留直接相关的上游用例供查阅。app/、baseline/、task_support/、scripts/、fixtures/ 和顶层构建文件是作者新增输入，按 LGPL-2.1-or-later 一并提供。

本地需要 C99 编译器、CMake 3.16 或以上、shell、pthread 和数学库。构建不访问网络。自带 CMakeLists.txt 只将原有字典构建器、生产引擎和随包 SQLite 接入 InputHost，不构建上游 curses 工具、文档、Python 压力测试或完整开发套件。

`bash task_support/run.sh baseline` 可运行现有正常基线。目标功能的接口、契约测试和示例尚未实现；`bash task_support/run.sh target` 要求新增这些材料并执行固定消费者。
