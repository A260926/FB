# Local rebase workbench

Node.js 22+、Git 2.47+、Google Chrome 为运行时；没有 npm 包和安装步骤。运行 node server.mjs 后打开打印的本地地址。页面读写内存计划，保存到临时 stateDir/plan.todo，试跑总是创建一次性样例仓库，不改用户仓库。

这是作者编写的 synthetic 应用上下文，src、server、public、fixtures 和测试不是 Git 上游文件。reference/ 是 Git v2.47.1 的原样源码、文档、测试和 COPYING，用于核对命令语义；运行时使用 PATH 中的 Git，不声称已经构建 reference 中的 C 源码。

已有能力：原始文本编辑、HTTP 保存、完整两分支样例和真实 Git rebase 试跑。尚无结构化编辑模型或虚拟提交图。node --test tests/baseline.test.mjs 运行现有生产基线；未来入口见 task_support/README.md。
