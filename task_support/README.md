运行环境：Node >=22.15（作者为v26）。不运行npm安装。register.mjs只让Node读取固定GLSL源码。

baseline经真实Renderer/Materials/Programs/Program/VertexArrayBindings绘制普通三角并释放材质。recording-gl.mjs替代GL设备而不替代生产缓存，链接错误可由gl.failLink配置，反射位置可由gl.attributeLocation配置。它不验证GLSL规范或真实像素。

target要求新增tests/shader-reload.target.mjs及examples/shader-reload.mjs。每个用例必须调用check，失败不可捕获后作为通过，提前退出也没有完成标记。固定API消费者不能移除。示例输出用本次新临时目录。起点缺少公开API；本目录不包含其生产实现。
