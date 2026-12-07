# 合同修订审阅编辑器

一个人为构造的合同短句修订审阅应用：原生浏览器页面负责正文、修订列表和批注，Go 标准库服务负责项目校验、修订决定、批注锚点与撤销/重做。不依赖 npm 包、数据库或在线账号。法律文本仅作为编辑材料，不提供法律分析。

## 启动

需要 Go 1.22+（仅标准库）和一个带 `node --test` 的 Node.js（仅测试用）。

```sh
go build -o app .
./app            # 监听 127.0.0.1:0，启动时打印 APP_URL=http://127.0.0.1:PORT
```

也可以指定地址：

```sh
APP_ADDR=127.0.0.1:8080 ./app
```

可选的服务端持久化：设置 `APP_STATE=/path/to/state.json` 时，每次操作后都会把项目与历史原子地写入该文件，启动时若文件存在则从中恢复（格式与“导出项目”相同）。未设置时状态只保存在进程内，导出/导入仍是跨会话的持久化方式。

```sh
APP_ADDR=127.0.0.1:8080 APP_STATE=./state.json ./app
```

打开启动日志中打印的 `APP_URL`。页面通过 `GET /api/project` 载入内置的 `fixtures/project.json`；也可以点击“导入项目 JSON”导入同格式文件。

运行测试：

```sh
go test ./...
node --test tests/editor.test.mjs tests/ui.test.mjs
bash sanity/target.sh
```

> 说明：部分沙箱禁止绑定本地端口。服务为此提供 `-stdio` 模式（逐行 JSON 请求/响应），Node 测试在无法绑定端口时自动改用该模式；浏览器正常使用时仍走 HTTP。

## 项目格式

```json
{
  "id": "contract-demo",
  "format": 1,
  "atoms": [{"id": "a", "text": "Payment is "}, ...],
  "proposals": [{
    "id": "r1",
    "author": "Lin",
    "delete": ["c"],
    "insert": [{"id": "e", "text": "45 "}],
    "after": "b",
    "status": "pending"
  }],
  "comments": [{
    "id": "n1",
    "start": {"atom": "c", "side": "before"},
    "end": {"atom": "d", "side": "after"},
    "text": "核对期限与尾句"
  }]
}
```

- `atoms` 是基线正文，`id` 永久唯一，`text` 保持原始 Unicode 文本。
- `delete` 指定要删除的基线原子（必须是 `atoms` 中的原子）；`insert` 给出要插入的新原子，插入内容只在其提案的审阅视图或（被接受后的）最终视图中可见；`after` 必须是基线原子，插入内容落在该原子之后。
- `status` 可取 `pending`（默认）、`accepted`、`rejected`、`conflicted`。导入时省略 `status` 视为 `pending`。
- `conflicted` 提案必须带 `conflict`：`{ "with": [接受的提案 id], "atoms": [实际相交的基线原子], "reason": "..." }`；导入会校验它与真实的删除范围一致。
- 两个提案的 `delete` 交集非空即交叠。已接受提案的删除范围之间不允许交叠。
- 批注端点是原子前/后的稳定缝隙 `{"atom": id, "side": "before"|"after"}`，不是字符串下标。端点可以指向基线原子或提案插入原子的永久 id。

## 正文视图

页面顶部有三个视图标签：

- **原始文本**：只显示基线原子。
- **最终文本**：只显示已接受提案的效果。pending 与 conflicted 提案绝不参与最终文本；没有接受任何提案时就是基线正文。
- **审阅视图**：显示基线正文，接受提案删除的原子加删除线，所有未拒绝提案插入的原子以插入样式显示，并标注作者与提案。

三个视图都由 Go 端从**同一份项目含义**派生；`GET /api/project` 的 `views` 与 `GET /api/export?view=<name>` 返回的文本来自同一个 `BuildView`。

## 页面操作

1. 在正文点击原子选择范围；`Shift+点击` 扩展到另一个原子。范围只能由基线原子组成。
2. “用所选范围提出替换”：填写作者与新文本后提交。新文本插入到被替换范围之前的基线原子之后（如果范围从第一个原子开始则锚定第一个原子），保证插入文本落在被替换的槽位中。新提案一开始是 `pending`；如果所选范围已被某个已接受提案删除，新提案会立即成为 `conflicted`。
3. “用所选范围添加批注”：起点为第一个原子的 `before`，终点为最后一个原子的 `after`。
4. 修订列表中每条提案显示作者、删除/插入内容、状态；“接受 (A)”与“拒绝 (R)”只对 `pending` 提案可用。点击列表项会定位正文。
5. 键盘：`↑/↓` 在修订列表移动焦点，`A` 接受，`R` 拒绝，`Enter` 定位正文；`Ctrl+Z` 撤销，`Ctrl+Shift+Z`/`Ctrl+Y` 重做；`Esc` 清除选择。

### 冲突规则

接受一个提案时，任何仍为 `pending` 且 `delete` 范围与其相交的提案立即变为 `conflicted`，**不会**按列表顺序自动接受或拒绝。冲突卡片显示：原提案内容与原作者、相交范围（原子 id）、与哪个已接受提案相交、以及原因。conflicted 提案会保留供用户重新提出修改，但对它再执行接受或拒绝会返回 `409` 且项目不发生任何变化。

对已决定（accepted/rejected）提案再次决定同样返回 `409`。样例中接受 `r1` 后正文为 `Payment is due 45 days.`，`r2` 必须是 `conflicted`。

### 批注锚点

批注用永久原子 id 与 `before`/`after` 缝隙表达。替换前后：

- 仍存在的原子上的端点保持原归属；
- 端点原子被真正删除时，端点落到该原子原来的缝隙，并按原左右偏向贴到相邻的存活原子（`before` 偏左、`after` 偏右）——例如原 `c/before` 在 `c` 被删除后变成 `e/after` 或 `d/before`；
- 整个批注范围都失去正文承载时标为 `orphan`，显示完整原引用（`original`），不会自动挪到邻近句子。

每个视图的批注在 `comments[].status`、`start`、`end`、`atoms`、`original` 中给出。

### 撤销/重做

新增提案、新增/修改/删除批注、接受/拒绝决定都作为**完整操作**进入历史；每次操作保存操作前后经过校验的完整项目状态，因此撤销接受会同时恢复冲突状态与所有批注锚点。导出文档携带历史，重新导入后可继续撤销/重做。切换视图只是本地渲染，不消耗历史。

## HTTP API

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/project` | 完整项目：`atoms`、`proposals`、`comments`、`history`、以及三个派生的 `views` |
| GET | `/api/export?view=final` | `{text, comments}`（`view` 可为 `final`/`original`/`review`）；`&full=1` 返回完整视图对象 |
| GET | `/api/export?format=document` | 可再次导入的完整文档 `{project, history}`（项目含全部原子身份、状态、作者、批注、冲突） |
| POST | `/api/import` | 导入裸项目（`fixtures/project.json` 形状）或完整导出文档；JSON 体 |
| POST | `/api/revisions` | 新建提案：`{author, delete:[atomId], insert:[{text}], after?}`；`after` 省略时按删除范围自动推导 |
| POST | `/api/revisions/{id}/accept` / `reject` | 审阅决定，JSON 体 `{}`；失败返回 `409` |
| POST | `/api/comments` | 新建批注：`{text, start:{atom,side}, end:{atom,side}, id?}` |
| PATCH | `/api/comments/{id}` | 修改批注（`text`/`start`/`end`） |
| DELETE | `/api/comments/{id}` | 删除批注 |
| POST | `/api/undo` / `/api/redo` | 撤销/重做一步完整操作 |

所有写操作先在克隆上执行并完整校验，失败时不安装任何改动。导入错误会给出具体位置，如：

- `duplicate id at atoms[4].id`
- `dangling atom at comments[0].end.atom`
- `overlapping accepted decisions at proposals[0].delete and proposals[1].delete (atom c)`
- `conflict range mismatch at proposals[1].conflict.atoms`

## 测试覆盖

- `editor_target_test.go`
  - `TestEditorTarget`：样例语义、三视图、冲突、409 不变性、批注跨删除的锚定、撤销恢复。
  - `TestEditorRoundTrip`：导出/导入保留原子身份、状态、作者、批注和未决冲突。
  - `TestEditorFailure`：重复 id、悬空端点/原子、非法交叠决定、语法错误的位置信息，以及失败后项目不变。
  - `TestEditorIntegration`：批注 → 接受 → 撤销（恢复冲突与锚点）→ 重做 → 拒绝 → 重新提出替换的连续会话，以及 orphan 场景。
  - `TestLiveEditorSession`：在允许绑定端口的环境中构建并启动真实二进制，走真实 HTTP。
- `tests/editor.test.mjs`（Node 内置测试器）：直接针对编译后的真实服务进程，覆盖交叠决定、锚点删除/orphan、撤销重做和导出重载；沙箱禁止 TCP 时使用同一服务的 `-stdio` 传输。
- `tests/ui.test.mjs`（无 npm 依赖的 DOM 垫片）：在 Node 中加载真实的 `web/app.js`，模拟点击/Shift 选段、填写表单、键盘决定、撤销重做、批注、导出/导入，并断言渲染出的 DOM，证明页面确实可编辑。
