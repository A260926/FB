# 结构笔记编辑器

Node >=22。运行 `node task_support/run.mjs baseline`；浏览器页面可用 `node task_support/serve.mjs` 后打开本机地址。此处的 Squire 可读源码与无构建依赖的发布文件一起保留；应用使用可信本地笔记的 DOMParser 适配器，不调用 DOMPurify。修改应用 src/*.mjs 可直接运行，修改 TS 上游仅作为阅读定位并不会改变发布文件。

新增功能契约见 docs/block-move.md。新增回归导出 cases 数组，每项 {group,name,run(check)}，group 为 structure、selection、history；run 中使用 check(布尔表达式,说明)，每项至少一次断言。可以额外使用 node:assert；不支持 skip。新增 examples/block-move.mjs 导出 async runDemo(document)，真正挂载应用、上移“乙”、撤销和重做并返回 {order,undoOrder,redoOrder} 三份文本数组。执行 `node task_support/run.mjs target` 会清除 output，运行已有基线、固定生产消费者、新增回归及示例，再生成 output/block-move.json；未提供的新文件故意不放空壳。

DOM 运行依赖仅用于离线自动化，不模拟操作系统输入法或布局。tests/runtime/node_modules 只包含发行包运行 JS、package.json 和许可证；删除了源码映射、类型声明、开发源码和文档，运行不使用这些文件。锁文件保留完整解析来源，Node 内建模块外没有在线运行依赖。
