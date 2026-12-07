运行环境：Node.js 22 或更新版本。依赖的 Domino 源码与许可证放在 vendor/domino，不需要 npm install。

node task_support/run.mjs baseline 调用当前生产功能。node task_support/run.mjs target 是完成后入口，需要新增 test/multi-group.test.mjs，通过 task_support/checks.mjs 的 scenario(name, async c => {...}) 注册以下场景，每个场景必须实际断言：memberships, edit-selection, membership-update, filter-sort, collapse-virtual, legacy。c.check 和 c.equal 分别提供真值和深比较断言。可在每个场景中添加多组输入。

task_support/dom.mjs 提供 Domino DOM 与固定几何：面板标题和 tab 条 20px、tab 分隔线 1px、splitter 5px。这是非浏览器的结构及状态回归支架，不模拟 CSS 布局引擎、真实键盘或辅助技术。需要时可另加浏览器示例；生产改动应直接作用于所附原始模块。
