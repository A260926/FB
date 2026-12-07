SoLoud 固定源码精简包。生产 core 与 NULLDRIVER 原样保留，许可证见 LICENSE。
需要 C++17 编译器、ar、bash 和系统线程库。bash task_support/run.sh baseline 编译生产路径并运行已有能力对照；不打开设备。task_support/signal.hpp 是可识别左右声道的持续测试输入和有历史的真实 Filter 实现，不替代混音器。
新增生产 .cpp 放在 src/core 下会被构建脚本编入。
