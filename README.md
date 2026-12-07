# 人员提及编辑器

应用基于pell发布文件运行，含普通富文本编辑、HTML预览和独立人员查找。src/directory.mjs是本地人员目录，src/people-search.mjs消费异步suggest，src/app.mjs实际创建pell控件。新增行内候选功能按docs/mentions.md实现；此时没有token扫描/IME控制器或choose实现。实现请修改src模块，可直接在浏览器运行，不必运行上游旧gulp依赖。

Node >=22，`node task_support/run.mjs baseline`运行现有生产输入和查找，`node task_support/serve.mjs`打开浏览器页面。`node task_support/run.mjs target`清除output后运行基线、固定的新API消费者、新增test/mentions.mjs和examples/mentions.mjs。新增测试导出cases数组，项为{group,name,run(check)}，group为composition、async、range，各组至少一个用例，每项实际调用check(布尔表达式,说明)；不支持skip。例程导出async runDemo(document)，挂载真实mountComposer，用hello <b>@l</b><i>i</i>! <u>tail</u>完成一次组合后查询并选择李明，返回{text:'hello @李明 ! tail',mentionId:'li',requests:1}，脚本核对后生成output/mentions.json。未提供的文件没有预填空壳。

离线DOM依赖与许可证在tests/runtime/node_modules，解析来源见dependency-lock.json；仅保留运行JavaScript、package.json和许可证，不需要npm安装。DOM环境不提供旧浏览器execCommand：world.mjs只允许pell初始化的defaultParagraphSeparator配置；queryCommandState/value是非编辑查询适配，格式按钮真实效果需在浏览器确认。自动化修改实际DOM并派发事件，不模拟操作系统输入法或可信硬件事件。
