# HLSLParser offline workspace

src/ 保持上游原样的基础解析/生成链（本次在其上新增了属性重新插值支持，见下），来源说明见 UPSTREAM_README.md，许可见 LICENSE。只需支持 C++17 的编译器和标准库。

`bash task_support/run.sh baseline` 会用真实 Parser/GLSLGenerator 生成普通材质，再由有限的 C++ 类型适配编译运行生成结果，核对 RGBA=(0.4,0.65,0.5,1)。只移除 GLSL 的版本与扩展预处理行，不替换主体表达式。

完成重新插值功能、checks/interpolation_target.cpp 与 examples/reinterpolate.cpp 后，运行 `bash task_support/run.sh target`。测试通过 task_support/check.h 注册 origins、calls、compat 三组；固定消费者 task_support/interpolation_smoke.cpp 会直接使用新增的选项与版本。生成器源文件均重新编译。

## 属性重新插值（EvaluateAttribute*）

HLSL 的三个显式样本位置求值 intrinsic 现在是**真实解析**的带类型重载调用，并在 GLSL 生成链中 lowering 到 GLSL 4.00 的原生插值函数：

| HLSL intrinsic | GLSL 4.00 生成 |
| --- | --- |
| `EvaluateAttributeAtSample(value, uint sample)` | `interpolateAtSample(<原全局输入>, int(sample))` |
| `EvaluateAttributeCentroid(value)` | `interpolateAtCentroid(<原全局输入>)` |
| `EvaluateAttributeSnapped(value, int2 offset)` | `interpolateAtOffset(<原全局输入>, <offset 缩放 helper>(offset))` |

开关与版本：

```cpp
M4::GLSLGenerator::Options options;
options.reinterpolateAttributes = true;          // 默认 false
generator.Generate(&tree,
                   M4::GLSLGenerator::Target_FragmentShader,
                   M4::GLSLGenerator::Version_400, // 新增枚举
                   "Material", options);
```

- 只有 **选项打开 + 片元阶段 + `Version_400`** 时才启用新链；其它组合（默认选项、Version_110/140/150/ES、顶点阶段）遇到这些 intrinsic 会以源文件位置报错并返回失败，不会产出半截结果。默认 Options / 旧版本的普通 Shader 输出保持逐字不变（baseline 数值基线不变）。
- 支持入口带 semantic 的 `float` / `float2` / `float3` / `float4`（及 half 同族）标量/向量参数，以及**现有的一层输入结构**的带 semantic 字段；不做通用接口展平。
- 原输入的 `linear`（映射为 GLSL `smooth`，即透视正确的线性）、`noperspective`、`centroid`、`sample`、`nointerpolation`（映射为 `flat`）限定会落在 `frag_<semantic>` 片元接口声明上；显式位置求值始终指向同一个带原限定的全局输入，因此沿用原输入的透视模式。
- 关键语义：入口包装 `main()` 先把 `frag_` 全局复制给局部参数再调用入口/helper；重新插值**不能**对这份局部副本求值。分析器按分量跟踪来源，可穿过多层非递归 helper 的 `in` 参数、纯转交返回值、未改写的局部副本、结构成员与分量 swizzle；`interpolateAt*` 的第一个参数永远是完整的原始全局变量，分量投影（如 `.yx`）放在调用之后并按原顺序选择分量。同一个共享 helper 在不同来源下使用时会生成内部特化克隆（名字经字符串池/已用名去重，不撞用户声明、不混淆重载），调用点改写为对应克隆名。
- `AtSample` 的第二参数 `uint` 发射时转成 GLSL 需要的 `int`；`Snapped` 的第二参数是 `int2`，分量以 1/16 像素为单位、运行时范围 [-8,7]，发射时经生成的缩放 helper 乘以 `0.0625` 得到 `interpolateAtOffset` 需要的像素空间 `vec2`。样本序号/offset 等带副作用的实参只在原表达式位置求值一次（短路、三元、循环条件、`continue` 等结构原样保留）。
- `nointerpolation` 输入直接保持该输入的常值（生成 `flat` 全局的分量投影，经轻量 carrier 仍会求值其它实参的副作用）。算术、构造值、builtin 输入（如 `SV_Position`→`gl_FragCoord`）、uniform、控制流汇合后不能唯一定位到同一 semantic 的值、被 `out/inout` 或赋值改写过的分量，都会在 intrinsic 位置报错，并给出丢失来源的位置与原因。循环/分支按回边与汇合做保守数据流；不可达函数不影响合法入口；可达的递归调用链会明确拒绝。
- 不修改原 AST、函数绑定、semantic 或 hidden 标记；同一棵树可反复生成、切换入口、失败后再生成普通 Shader，也可用 `HLSLGenerator` 回写 HLSL 后再次解析生成。

## 检查与示例

- `checks/interpolation_target.cpp` 不定义 `main`，通过 `task_cases`/`task_case_count` 与 `TASK_CHECK` 注册 `origins`、`calls`、`compat` 三组用例。`calls` 组会把真实生成的 GLSL 与内嵌的有限 C++ 宿主适配一起编译执行：两个输入在四个样本上取值不同，实际核对 UV 分量/顺序、`interpolateAt*` 调用次数、样本参数序列与分支副作用；适配的插值函数按地址识别原始全局输入，误传局部副本会直接失败。
- `examples/reinterpolate.cpp <输出目录>` 真实翻译含两个输入、共享 helper 与动态位置参数的材质，写出 `sample.glsl`、`centroid.glsl`、`snapped.glsl`（均以 `#version 400` 开头）。
- 仅需 C++17 与标准库，不需要 GPU、窗口或额外 Shader SDK；测试中的运行期适配会调用本机 C++ 编译器编译生成的有限 GLSL 子集。
