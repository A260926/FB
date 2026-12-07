需要 C99 编译器、make、ar 和系统 C/math 标准库。源码、内置字体和许可证已随附，不运行包管理器或联网下载。

bash task_support/run.sh baseline 编译并调用真实 textarea/label/软件绘制链。bash task_support/run.sh target 会重新链接 tests/preedit.c 与生产静态库；新增源通过 task_support/check.h 的 TASK_CHECK 注册 struct task_case task_cases[] 和 task_case_count。projection、geometry、commit、limits、lifecycle、legacy 六个 group 均至少有一个实际断言的 case。

编译配置固定在 task_support/Makefile：LV_CONF_SKIP 使用上游默认配置；选中文字支持开启；malloc/string/sprintf 使用系统 C 标准库；日志关闭。没有显示服务器、GPU、系统输入法或浏览器依赖。测试可像 baseline 一样通过 lv_display_create 和软件 flush 回调建立屏幕，事件直接通过公开接口驱动。
