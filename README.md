# micro-gl headless workspace

include/ 原样取自 micro-gl，说明见 UPSTREAM_README.md，许可见 LICENSE.MD 及子目录。只需 C++17 编译器和标准库，不运行 SDL 示例。

`bash task_support/run.sh baseline` 编译真实 canvas 三角覆盖、Shader 和 z_buffer，核对正常遮挡、RGB、深度及覆盖。

完成32位范围修复、checks/range_target.cpp 与 examples/range_render.cpp 后运行 `bash task_support/run.sh target`。检查通过 task_support/check.h 注册 ranges、perspective、windows 三组，不定义 main。脚本编译时启用 UndefinedBehaviorSanitizer，并执行独立的 range_witness.cpp 和示例。基线及见证分别用来查看正常小面和原大面问题。
