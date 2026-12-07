# Structured rebase editing contract

Node.js 22+，Git 2.47+。系统 Chrome 路径默认 `/Applications/Google Chrome.app/Contents/MacOS/Google Chrome`，可用 CHROME 指定。没有 npm 安装。`reference/` 是固定 Git 源码及文档，只作语义依据，不参与编译；Git 是本机运行时工具。应用仅操作 `makeRepository` 创建的示例仓库，不能拓展为读取用户仓库。

## Production model

新增 `src/plan.mjs`，导出 `openPlan(text)`。返回会话的方法为 `snapshot()`、`serialize()`、`move(ids,beforeId)`、`rename(labelLineId,newName)`、`undo()`、`redo()`。编辑方法同步执行；失败抛出带 code 的 Error，完整状态和历史保持不变。undo/redo 边界返回 false，成功返回 true；其他编辑的返回值不限。只成功且有净变化的编辑增加一条历史并截断 redo；原位移动、同名改名不占历史、不清 redo。

snapshot 返回且仅返回 `{text,rows,nodes,head,labels,errors,canUndo,canRedo}`。rows 是物理行序列，每项 `{id,raw,command}`；首次读入依物理行从1分配 L1、L2……，末尾换行不凭空生成一行，raw 包含本行行终止符，command 为规范全名，注释/空行为 comment。行 ID 在重排及历史往返中不变。未改行 raw 逐字保留，包括别名、缩进、tab、subject 中的 #、CRLF 以及末行无换行。输出连接 raw，不整体格式化。

支持 pick/p、squash/s、fixup/f、label/l、reset/t、merge/m。前三者后接7到40位十六进制对象名和可选 subject；fixup 的 -C/-c 不在此次支持范围。label 后仅一个名字，格式 `[A-Za-z0-9][A-Za-z0-9._-]*`；reset 后一个标签名，merge 只支持 `merge -C <oid> <label>...`，可以合并多个标签。reset/merge 的参数后允许空白再接 # 注释；注释中的名字不是引用。全行注释允许缩进；pick 的 subject 不作脚本或引用解析。其他命令及语法不合法的行保留原文并使整个会话只读：rows/text 仍可查看，nodes=[]、labels={}、head=null，errors 只有第一处错误 `{code,lineId}`。先报告最早语法/不支持命令错误；语法正确才顺序解释并报告第一个语义错误。错误码为 UNSUPPORTED、SYNTAX、DUP_LABEL、UNRESOLVED_LABEL、ORPHAN_FOLD；只有 readonly 输入的 serialize 和编辑抛 READ_ONLY。预览不能调用 Git 或运行计划。

图是“执行指令所要求的拓扑”，不预测补丁冲突、空提交省略、fast-forward 或新对象哈希。nodes 起始有 `{id:'onto',parents:[],sources:[]}`；HEAD 初始 onto，labels 初始空。pick 创建 `{id:'N:'+行ID,parents:[旧HEAD],sources:[本行ID]}` 并推进 HEAD；squash/fixup 创建新节点，parents 复制旧 HEAD 的 parents，sources 是旧 HEAD 的 sources 后追加本行ID，旧节点不改不删；HEAD 是 onto 时折叠报 ORPHAN_FOLD。label 捕获执行当时的 HEAD，不能重定义；reset 只改 HEAD；merge 按当前 HEAD、各标签的书写顺序创建父列表，sources 只有 merge 行 ID。标签必须先定义后引用；标签表始终指向其捕获的旧节点，不被后来的 fold 改写。节点按创建次序保留，包括不再是当前 HEAD 的旧节点及冗余父边；head 是最后 HEAD。初始 labels 中没有隐式 onto，常见开头 `label onto` 是真实声明。

move 的 ids 必须非空、无重复，是当前 rows 中连续一段（可含注释/空行），并按当前顺序列出；beforeId 是段外现存行 ID，null 表示末尾。先从原文移除这段，再插到目标之前。候选文本必须可解释，且每个 squash/fixup 所得 sources 的第一行 ID 与移动前一致，否则抛 FOLD_TARGET_CHANGED；并非禁止整个带 fold 的组移动。无效选择/目标抛 INVALID_SELECTION；候选语义错误沿用上述代码。合法移动可以改变 pick 的父边以及标签捕获位置，不要求无条件固定全部父关系。

rename 只接受 label 行 ID，不是标签字符串；新名格式非法抛 INVALID_LABEL，重名抛 DUP_LABEL，非标签行抛 INVALID_SELECTION。只替换这一声明及实际 reset/merge 引用的名字 token，保留其余每个字节，不替换 subject、注释或另一个 token 的子串。成功编辑后 snapshot 的 text、图、历史能力必须同步完成。

## App integration

server.start 使用 openPlan 代替 raw session；`GET /api/session` 返回 snapshot。新增 `POST /api/edit`，JSON 为 `{type:'move',ids,beforeId}`、`{type:'rename',id,name}`、`{type:'undo'}` 或 `{type:'redo'}`，返回新 snapshot；拒绝返回400及 `{code,error}`。`POST /api/save` 通过同一 session.serialize 保存；只读输入不能保存或试跑。保留原始查看、保存、临时仓库试跑，不能让客户端字符串绕过服务端模型。现有 raw-session 的独立 API/基线继续兼容；旧 `/api/text` 若保留可用 openPlan 整体重新载入文本，重新分配 ID/清空历史，不冒充一次结构编辑。

public/app.mjs 导出异步 `mountPlanEditor(root,{text,save})`。页面原文视图 `[data-raw]` 为 textarea，其 value 随模型更新；图视图 `[data-graph]` 文本是 JSON `{nodes,head,labels}`，错误区域 `[data-errors]` 展示 code。每行一个 `[data-row-id]`，行选择 checkbox 带 `[data-select]` 且 value 为行 ID；`[data-before]` select 的值为目标行ID或 end。`[data-action=move|undo|redo|save|rename]` 是按钮，`[data-label-name]` 输入框用于给唯一选中的 label 改名。成功移动后清空勾选；失败保持原文/图/历史，显示原因；每次操作同步刷新 DOM（save 可以异步）。save 回调实际收到 session.serialize 的文本。正常 index.html 要使用这个编辑面；实际页面的 save 回调应由服务端模型重放编辑或在服务端重新解析后保存，不能仅保存未经检查的隐藏字段。

## New regression and example entries

新增 `tests/plan.test.mjs`，导出 cases 数组，至少有名为 syntax、graph、editing 的三个组；每项 `{name, async run(check) {...}}`，通过 check(actual,expected,message) 调用 Node deepStrictEqual，每组至少3次实际结果比较。不能 skip/todo。覆盖原文往返/定点改名、标签在折叠前后捕获不同节点、重排合法依附组及拒绝换目标、引用失效、undo/redo 和失败后历史不变。

新增 `examples/rebase-preview.mjs`，读取 fixtures/snapshot.todo，用真实 openPlan 把 L3 标签改为 saved-tip，生成 out/rebase-preview.json，内容为 `{text:session.serialize(),snapshot:session.snapshot()}`。不要硬编码预览结果。运行器会先删掉 out 再执行，缺文件、空文件、错误 JSON 或结果不对应当前模型均失败。浏览器页面也应能查看这个结构并正常操作。

运行 `bash task_support/target.sh`：先旧基线，再新回归的独立子进程守卫，再固定生产 API/HTTP/真实 Git 消费者、真实 Chrome 页面操作和清理旧输出后的新例程。缺实现/缺测试/空测试/零比较/skip/提前退出/错误退出均失败。`bash task_support/run.sh baseline` 只检查当前已有的 Node/HTTP/Git 行为；浏览器单独运行 `node task_support/browser.mjs baseline`。系统浏览器不可启动时应记为未验证，不能当作浏览器通过。
