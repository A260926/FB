# 固定的离线构建输入

生产源码来自libffi固定提交 de7afe7aa9e8ab7ac36429428a7222caae1e7988。原Git源码包含configure.ac/Makefile.am，准备时以LIBTOOLIZE=glibtoolize autoreconf -fi生成release式configure、Makefile.in、宏与辅助脚本；20个新增、2个再生文件的逐文件来源和hash由作者清单记录。LICENSE-BUILDTOOLS及各生成文件原通知保留。

这22份准备文件在原归档的独立副本上短复现并逐字节一致。工具版本为：
- autoreconf: autoreconf (GNU Autoconf) 2.73
- autoconf: autoconf (GNU Autoconf) 2.73
- automake: automake (GNU automake) 1.18.1
- aclocal: aclocal (GNU automake) 1.18.1
- glibtoolize: glibtoolize (GNU libtool) 2.6.2
- m4: GNU M4 1.4.6

运行task_support/install.sh直接执行随附configure，并显式禁用maintainer mode后make；不再调用autoreconf或下载。私有验证在全部生成工具均被阻断、外网禁用、configure.ac时间更新的副本上完成install与原FFI基线，均为0且没有生成工具调用。生成的Makefile.in等是构建输入，.task-build、对象文件和日志是构建输出，不进入初始源码。

新增ABI模糊测试仍由后续实现提供；这些构建材料没有提供类型生成、双向oracle或缩减器实现。
