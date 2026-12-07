基线仅验证固定源码已有能力。需要 Node.js 26 或更新兼容版本；无 npm 安装、运行依赖或网络访问。

从源码根运行 node task_support/baseline.mjs。支架用 Node 内置 TypeScript 类型擦除，移除上游 ./types 中纯类型导入，再将 utils/var 的相对模块引用替换为数据模块 URL；不改生产函数。事件目标采用 Node EventTarget，仅提供 tagName、readOnly 等过滤属性，不模拟 DOM 冒泡、布局或浏览器输入。
