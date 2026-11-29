# HLSLParser offline workspace

src/ 保持上游原样，来源说明见 UPSTREAM_README.md，许可见 LICENSE。只需支持 C++17 的编译器和标准库。

`bash task_support/run.sh baseline` 会用真实 Parser/GLSLGenerator 生成普通材质，再由有限的 C++ 类型适配编译运行生成结果，核对 RGBA=(0.4,0.65,0.5,1)。只移除 GLSL 的版本与扩展预处理行，不替换主体表达式。

完成重新插值功能、checks/interpolation_target.cpp 与 examples/reinterpolate.cpp 后，运行 `bash task_support/run.sh target`。测试通过 task_support/check.h 注册 origins、calls、compat 三组；固定消费者会直接使用新增的选项与版本。生成器源文件均重新编译。
