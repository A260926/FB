从源码根运行 `sh support/check.sh baseline`。需要 CMake、C++17 编译器和标准库，无需 GoogleTest、Python 或网络。构建产物在临时目录，退出时清理。

`sh support/check.sh target` 要求新增 `tests/unicode_paragraph.cpp` 实现 `void RunUnicodeParagraphChecks()`，并用 support/check.hpp 的 task::Group(name,fn) / task::Check(condition,message) 执行 rules、layout、reflow、compatibility 四组。缺文件、缺组、空组、编译错误或断言失败非零退出。此处只有运行支架，没有目标实现或目标测试。

unicode/17.0.0 提供固定 UAX14 revision55、LineBreak/UnicodeData/EastAsianWidth/emoji-data 及完整 LineBreakTest；许可见 unicode/LICENSE.txt。官方数据和规范作为离线输入，不代表已有分类器或断行算法。

请在真实 FTXUI Screen 和 DOM 上检查每行实际 CellAt 内容与节点高度。断点规则通过公开生产入口核对完整 LineBreakTest，不能只读取预期数据再与自身比较。宽度变化复用同一节点，另建同内容新节点作布局对照。
