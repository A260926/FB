# 原文批注与延迟确认协议
createReviewStore(doc, annotations) 同步返回对象，doc 为 app/schema.mjs 的真实 Node，annotations 为有唯一非空字符串 id、字符串 body、整数 from/to 的数组，0<=from<to<=doc.content.size。每条选择至少包含一个文本字符；非文字结构位置不成为片段。初始化 quote 等于 doc.textBetween(from,to,'\n')，之后永不修改。批注输出保持创建顺序。创建时把原始选择按文本块裁成片段，同块内相邻选择合并；marks不同而分开的相邻文本节点不阻止合并。

snapshot() 返回独立可改写的 JSON：{doc,annotations,revision,undoDepth,redoDepth}。doc为Node.toJSON()；批注项为{id,body,quote,status,fragments}，status取active/orphaned，fragment为{from,to,text}，text为当前doc.textBetween(from,to)。片段只覆盖同一个文本块内的非空原文，升序、不交叠，不能跨被排除的新字合并。改写输入annotations或任意旧快照不影响内部状态。

apply(stepJSONs) 按真实Step.fromJSON执行，支持该schema上的ReplaceStep、ReplaceAroundStep、marks与属性步骤，不要求第三方自定义Step。文字插入（含恰在边界）不纳入既有批注；被替换的原字符消失，新文字没有其身份，即使一次apply最终文档与旧文档相同。ReplaceAroundStep的gap内文字保留；纯结构split/join/wrap/lift不删除所保留的文字。全部文字消失时保留孤立实体，不按相同文本、块序号或旧坐标重新附着。

capture(from,to) 用相同的范围校验返回{key,revision,quote}，key为可持有的字符串。它绑定捕获时的原文字符集合和当前revision，不增加历史或更改snapshot。capture返回值可改写，不改变内部捕获记录。addComment(key,{id,body})使用内部记录，按原有文字到当前文档的存活关系创建批注；部分原字被删时只引用剩余片段，全部被删仍创建orphaned并保存原quote。key可复用来写不同id的批注，不被一次失败消费；未知key、重复id或不合法范围/参数须拒绝。

初始revision=0。每次成功且真实改变状态的apply/addComment创建全局单调递增整数revision，从1开始，永不复用；每次调用一个历史单位。capture只在创建它的revision等于当前revision或是当前状态的历史祖先时可确认。不能只用捕获revision<=当前revision判断。undo退回到更早状态时，来自被退回后继的capture暂不可确认，redo到该版本后又可确认；新提交清空redo并创建分支后，被丢弃分支上的capture永远不再成为新分支祖先，而共同祖先上的capture仍有效。失败不得改动redo或revision。由addComment创建的状态同样参加祖先链。

apply/addComment返回当前snapshot；任一步失败抛Error子类，文档、批注、revision、undo/redo两栈均不变。真实变化要同时比较doc与批注身份/片段，相同字替换导致批注消失也算变化；空apply、格式或步骤最终没有改变整体状态时不增加记录，也不清redo。undo/redo返回布尔值，无记录false且不变，有记录true并恢复对应doc、annotations、原revision。下一次新提交仍用从未用过的revision。captured记录不随undo销毁，但资格取决于当前祖先关系。单人串行，不要求协作、远程变基或跨会话持久化capture。

app/controller.mjs是生产入口，createReviewController(doc,annotations)应委托同一个store，提供上述六个方法。renderer接受snapshot生成可读HTML。新examples/review-replay.mjs读取fixtures/review.json，从控制器执行真实操作，输出{states:[{label,snapshot}]}到output/review.json，并将每个状态的文稿、revision和批注片段列在output/review.html。至少8个状态，含延迟确认成功、孤立批注和分叉拒绝后的后续正常提交。失败记录可显示错误，但snapshot必须来自控制器，不自行拼写成功状态。

node tools/verify.mjs从固定npm发行件准备build/index.js，运行新增 cases/check 回归、固定消费者和例程。先删旧JSON/HTML；缺文件、空输出、零测试、错误退出失败。新增测试须断言精确片段位置/文字、结构保留和版本资格，不只比较数量。TypeScript原源码在upstream/src用于核查；node_modules/prosemirror-transform/dist/index.js来自同提交npm发行件并被build脚本实际复制加载。若修改库核心，必须修改实际加载路径，不能只改未消费的源码。初始应用只有文档step应用和静态批注显示，没有锚点存储器或延迟确认。

新增回归的公开接口：`test/anchors.test.mjs` 必须导出非空 `cases` 数组，每项仅有非空且不重复的字符串 `name` 与函数 `run(check)`，不接受 skip、todo 或其他字段，不使用 node:test 的注册接口。固定运行器逐例调用并等待 run 返回的 Promise（若有）；异步工作须等待完成。每例至少一次通过传入的 check 执行内容断言：`check.ok(value,message?)`、`check.equal(actual,expected,message?)`、`check.deepEqual(actual,expected,message?)`、`check.throws(fn,expected?,message?)`，语义分别等于 Node assert/strict 的 ok、strictEqual、deepStrictEqual、throws。应对生产 API 的实际文档、片段、quote、revision 或异常行为断言，常量断言不能替代这些内容覆盖。自行导入的 assert 不计入本协议的断言数。

`node tools/run-regressions.mjs test/anchors.test.mjs` 在独立子进程运行上述模块；断言计数由固定 worker 维护，不读取测试打印的计数。缺失/空模块、零用例、任一零断言用例、skip/todo、断言失败（即使被回调捕获）、抛错、Promise 拒绝、超时和提前 process.exit(0) 均失败；只有完整运行所有用例并收到 worker 完成信号、进程正常结束才成功。新增测试需覆盖上述精确片段/结构和版本契约，固定消费者继续独立检查生产控制器，回放仍清理旧输出后重建。
