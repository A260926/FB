# ReviewDelete —— Quill 可选审阅删除模块

开启后，用户的删除不会立刻从文档中消失，而是变成一个**待审删除区间**：

- 被删的文字 / 行内对象（图片等 inline embed）**仍然在真实的 Quill Delta 中**，只是带上
  内联标记格式 `review-delete: <id>`，渲染为带删除线/底色的 `<span class="ql-review-delete"
  data-rd-id="...">`；文本依旧可见、可选中、可编辑。
- `accept(id)` 才执行真正的删除；`reject(id)` 移除标记属性，内容恢复普通样式。
- 每个待审区间有稳定 `id`；两个不相邻的删除 gesture 永远是两个 item，即使后来外部编辑
  让它们在坐标上相邻，也不会合并。
- 标记就是 Delta 属性，因此 staging / accept / reject 都是普通 Quill 变更，内置
  History（Ctrl/Cmd+Z、Ctrl/Cmd+Shift+Z）的逆 Delta 会同时恢复内容、标记与光标。
- 不使用任何“额外隐藏副本”：模块唯一的文档事实来源就是 `quill.getContents()` 的真实
  Delta；注册表只是其上的索引/缓存，每次变更后与 Delta 扫描对账。

文件：

- 模块：`../../src/modules/review-delete.ts`（默认导出 `ReviewDeleteModule`，并导出全部
  纯函数与类型）
- 标记 Blot：`../../src/formats/review-delete.ts`（`ReviewDeleteMark`，inline blot）
- 单元测试：`../../test/unit/modules/review-delete.spec.ts`（23 个用例，浏览器 runner）
- 双编辑器示例：本目录 `index.html` + `demo.js` + `styles.css`
- 真实 Chrome 自检脚本：`verify.js`（Playwright，加载本目录页面）

## 启用

模块与标记格式已在 `src/quill.ts` 注册（UMD 构建 `dist/dist/quill.js` 自带）。

```js
const quill = new Quill('#editor', {
  theme: 'snow',
  modules: {
    history: { delay: 0 }, // 测试/需要精确逐条撤销时建议 delay: 0
    'review-delete': {
      enabled: true, // 默认 true；也可以构造后 rd.enable(false) 临时关闭拦截
      // format: 'review-delete', // 标记属性名，一般不用改
      // idPrefix: 'rd',
      // injectStyles: true,     // 自动注入标记样式
    },
  },
});

const rd = quill.getModule('review-delete');
// 也挂在 quill.reviewDelete 上
```

TS 源码消费者也可以从入口导入：

```ts
import Quill, {
  ReviewDeleteModule,
  mapSegmentsThroughDelta,
  scanMarkerRuns,
} from 'quill';
```

## 模块 API

### 生命周期 / 开关

| 成员 | 说明 |
| --- | --- |
| `rd.enable(enabled = true)` | 开关“新的用户删除”拦截；关闭后 Backspace/Delete、`deleteText(..., 'user')` 等走 Quill 原生行为。已有待审区间仍保留并继续跟随外部 Delta 映射。 |
| `rd.disable()` | `enable(false)` 的快捷方式。 |
| `rd.isEnabled()` | 当前是否拦截。 |
| `rd.destroy()` | 还原 `updateContents` / `deleteText` 实例包装、移除监听与捕获按键监听。 |

### 查询

```ts
interface ReviewSegment { start: number; end: number } // 半开区间 [start, end)，Quill Delta 坐标
interface ReviewItem {
  id: string;                 // 同时是 Delta 标记属性的值
  createdAt: number;
  segments: ReviewSegment[];  // 当前坐标下的若干段（外部插入/删除可能把一个区间切开）
}

rd.getItems(): ReviewItem[];      // 按首段位置排序的快照副本
rd.getRanges(): ReviewItem[];     // 别名
rd.getItem(id): ReviewItem | undefined;
rd.exportReview(): ReviewExport;  // 侧车 JSON（见下）
rd.exportDelta(): Delta;          // = quill.getContents()，含 review-delete 标记
rd.exportCleanDelta(): Delta;     // 剥离全部 review-delete 属性后的 Delta
```

### 操作

| 方法 | 行为 / 返回 |
| --- | --- |
| `rd.stageRange(index, length, options?: { id?: string; source?: EmitterSource })` | 把任意当前文档区间登记为待审项（与用户删除同一套标记机制），返回 `ReviewItem`。 |
| `rd.accept(id): Delta \| null` | 按当前标记运行的坐标真正删除该 item 的全部标记单元；返回应用的 Delta（id 不存在返回 `null`）。该变更是 USER 源，进入 History。 |
| `rd.reject(id): Delta \| null` | 对标记段应用 `{ 'review-delete': null }` 移除标记，内容不变；同样进入 History。 |
| `rd.acceptAll(): Array<{ id, delta }>` | 依次接受全部待审项。 |
| `rd.rejectAll(): Array<{ id, delta }>` | 依次拒绝全部待审项。 |
| `rd.applyExternalChange(delta: Delta \| Op[]): Delta` | **外部变更入口**：等价于 `quill.updateContents(delta, 'api')`，但语义上明确表示“来自另一个编辑器/协作端”；待审区间会通过 Delta 映射管道更新。 |
| `rd.highlight(id: string \| null)` | 给对应标记 DOM 加 `ql-review-delete-active` 类（示例面板联动用）。 |
| `rd.on(handler): () => void` | 订阅模块事件，返回取消订阅函数。事件也会以 `quill.emitter.emit('review-delete', payload)` 发出。 |

事件 payload：

```ts
interface ReviewDeleteEventPayload {
  type: 'stage' | 'accept' | 'reject' | 'change';
  items: ReviewItem[];        // 每次事件都带最新快照
  id?: string;
  item?: ReviewItem;
  delta?: Delta;
}
```

### 拦截覆盖面（如何保证“绕不过”）

模块在三个层面收口所有用户删除路径：

1. **实例方法包装**：构造时保存原始 `quill.updateContents` / `quill.deleteText`，
   包装器只在 `source === 'user'`、模块启用、且不是 History 重放
   （`quill.history.ignoreChange === true`）时把删除改写为标记；API / 外部源
   （`'api'`）一律原样应用，只触发区间映射。
2. **容器捕获阶段 keydown 监听**：在 `quill.container` 上以 capture 方式监听
   Backspace/Delete（无 Ctrl/⌘/Alt；允许 Shift），按 Quill 同样的规则处理
   代理对（astral 字符占 2 个索引）与折叠/非折叠选区，直接 `stageRange` 并
   `preventDefault + stopPropagation`，先于 Quill root 上的按键绑定和浏览器默认
   删除执行。仅含换行的结构性删除（段首 Backspace 合并段落等）不抢占，留给 Quill
   自己的行合并逻辑，包装器对“无可标记内容”的删除跨度也会回退为原生删除，避免产生
   半个审阅区间。
3. Quill 内部所有删除路径最终都经过上述入口：键盘选区删除 `deleteRange`、
   `Input` 的 beforeinput 替换与 compositionstart 选区替换、Clipboard 剪切与粘贴
   替换，均被覆盖。粘贴 / 组合输入是原子的：选区先整体成为一个待审项，随后插入的
   新内容是普通 Delta 操作，不会给新内容打上标记，也不会留下半段标记。

History 撤销/重做重放时 `History.change` 会置 `ignoreChange = true`，包装器据此
直通原始 Delta，因此 accept 的删除逆 Delta（含原标记属性的 base slice）、reject 的
属性逆 Delta、staging 的去标记逆 Delta 都按 Quill 原生历史链回放；模块的
`text-change` 监听再扫描真实 Delta，按相同 id 重建/移除 item，光标由 History 的
stack item range 恢复。

## Delta 导出规则

### 1. 标记属性（带审阅状态的 Delta）

标记是普通内联格式，属性键为 `review-delete`，值为审阅项 id 字符串：

```json
[
  { "insert": "Hello " },
  { "insert": "world", "attributes": { "review-delete": "rd_1", "bold": true } },
  { "insert": { "image": "data:image/png;base64,..." },
    "attributes": { "review-delete": "rd_1" } },
  { "insert": "\n" }
]
```

- 坐标空间与 Quill 完全一致：JS 字符串 UTF-16 码元各算 1，内嵌对象（image 等）
  算 1；行尾 `\n` 是块终止符。
- 同一 id 可以覆盖多个不连续的 op（文字 + embed + 已有格式）；Parchment 会把相邻
  同值标记合并为同一个 `<span data-rd-id>`，不同 id 即使相邻也保持不同 span。
- 导出带标记 Delta：`rd.exportDelta()`（或 `quill.getContents()`），可用于审阅端之间
  交换；对端只要注册了 `ReviewDeleteMark` 即可还原样式与 id。
- 发布/定稿导出干净 Delta：`rd.exportCleanDelta()` 用 `stripReviewMarkers` 删除
  `review-delete` 键，保留 bold/link/image 等所有其它属性。

### 2. 侧车导出

```ts
rd.exportReview();
// {
//   kind: 'quill-review-delete',
//   version: 1,
//   format: 'review-delete',
//   boundaryRule: 'half-open [start,end)',
//   exportedAt: '2026-12-07T00:00:00.000Z',
//   ranges: [{ id: 'rd_1', createdAt: 1796579297854, segments: [{ start: 2, end: 7 }] }]
// }
```

### 3. 外部 Delta 的位置映射与边界归属（左闭右开）

待审区间统一表示为半开区间 `[start, end)`，拥有旧文档中满足
`start <= i < end` 的单元。纯函数 `mapSegmentsThroughDelta(segments, change, oldLength?)`
按 Delta op 流逐段变换：

- `retain(n)`：旧单元区间 `[oldPos, oldPos+n)` 原样映射到新坐标
  `[newPos, newPos+n)`（属性不改变长度）。
- `delete(n)`：对应旧单元被移除，从映射结果中丢弃；删除落在区间内部会裁剪/分裂。
- `insert`（字符串或 embed，长度按 Quill `Op.length`）：只占据新坐标，**永远不属于**
  旧区间。
- 未显式 retain 到末尾的 Delta 按“隐式 retain 剩余旧文档”处理（需要传入
  `oldDelta.length()`，模块在 `text-change` 中自动传入）。

由此得到明确的边界插入归属：

- 插入恰好在左边界 `p == start`（`retain(start).insert(...)`）：插入内容位于区间
  第一个被拥有单元之前，归属**外侧（左边）**，映射后的 `start` 跳过插入长度。
  例：`[2,5)` 经 `retain(2).insert('AB')` → `[4,7)`。
- 插入恰好在右边界 `p == end`（`retain(end).insert(...)`）：插入内容位于最后一个
  被拥有单元之后，归属**外侧（右边）**，映射后的 `end` 保持在插入之前。
  例：`[0,5)` 经 `retain(5).insert('AB')` → `[0,5)`。
- 插入在区间内部：区间围绕新内容分裂成两段（新插入单元不被标记）。
- 外部**格式化**（`retain(...).retain(n, { bold: true })`）不改变长度，区间坐标
  不变，标记属性与新格式在同一 op 上共存。

模块在每次 `text-change` 后先调用该映射更新所有 item 的 segments，再用
`scanMarkerRuns(quill.getContents(), format)` 扫描真实 Delta 对账：发现 Delta 中
新出现的 id（如撤销 accept 后标记随逆 Delta 回来）就重建 item；标记属性消失的 id
（accept/reject/撤销 staging）就移除 item。因此注册表与文档永远一致，撤销/重做、
外部更新、History 重放都不会错位。

### 4. 不合并规则

合并只可能发生在“同一 id 的连续标记 run”（扫描时相邻同 id op 合并）。不同删除
gesture 生成不同 id（`idPrefix` + 自增序号），即使外部删除把它们之间的空隙删掉、
两个区间变成相邻坐标（如 `[0,2)` 与 `[2,4)`），它们仍是两个 item、两个
`data-rd-id`、可分别接受/拒绝；接受其中一个只删除它自己的标记 run，另一个的坐标
由映射管道继续跟随。

## 双编辑器示例

`index.html` 提供两个编辑器：

- **编辑器 A**：安装 `review-delete`，带格式工具条、内嵌图片按钮、待审区间面板
  （每项显示 id、原文片段、坐标与“接受/拒绝”）、全部接受/拒绝、标记高亮联动、
  Delta/侧车导出面板和事件日志、启用开关。
- **编辑器 B**：普通 Quill（无模块），在其中输入/格式化/删除会监听其
  `text-change` 并调用 `rdA.applyExternalChange(delta)`，即真实的外部
  `updateContents(..., 'api')` 链路；页面还提供“运行交错更新脚本”，自动演示
  前缀插入、左边界插入、外部加粗、删除中间空隙导致两个区间相邻但不合并的全过程。

运行：

```bash
# 1) 构建 UMD 包（示例通过相对路径引用 packages/quill/dist/dist/quill.js）
npm run build -w quill
# 2) 直接用浏览器打开 packages/quill/examples/review-delete/index.html
#    （file:// 即可，脚本是普通 <script>，无需服务器）
#    或：
cd packages/quill && npx serve .
#    访问 http://localhost:<port>/examples/review-delete/index.html
```

真实 Chrome 自检（需要本机 Chrome 与 Playwright；脚本会启动系统
Google Chrome，加载 file:// 页面，跑模型场景 + 可信键盘 Backspace/Cmd+Z +
真实点击接受按钮 + 交错脚本）：

```bash
node packages/quill/examples/review-delete/verify.js
# 可用 REVIEW_CHROME_PATH=/path/to/Chromium 覆盖浏览器路径
```

## 测试

正式单元测试在 `test/unit/modules/review-delete.spec.ts`，随包的浏览器 runner 运行
（真实 Chromium + Playwright，覆盖嵌入对象、键盘/剪切/粘贴/组合输入、边界映射、
交错外部更新、相邻不合并、accept/reject 与撤销链光标恢复等 23 个用例）：

```bash
npm run test:unit -w quill -- review-delete
# 或直接：
cd packages/quill && npx vitest run --config test/unit/vitest.config.ts test/unit/modules/review-delete.spec.ts
```

在没有可用本地端口/Playwright 浏览器的沙箱里，可用 jsdom 配置跑同一规格
（不启动浏览器服务器）：

```bash
cd packages/quill && npx vitest run --config test/unit/review-delete.jsdom.config.ts
```

> 注：jsdom 不实现 `Range#getBoundingClientRect` 且不会执行非可信按键的浏览器默认
> 编辑，规格内已做环境兼容处理；权威结果以浏览器 runner / `verify.js` 为准。
