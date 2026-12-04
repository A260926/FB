# reviewFollow — Quill 可选协作选区跟随模块

`reviewFollow` 是 Quill 2 的可选模块：接收**本地提供**的协作者选区消息（不包含任何网络层），
用独立的 DOM 装饰绘制每位协作者的姓名标签、折叠光标或跨行选区，并可以跟随指定协作者——
只滚动编辑器视口，把目标选区的末端带进可见区域，**绝不调用 `setSelection`、不抢焦点、
不触发本地 `selection-change`**，因此旁观者自己的编辑位置始终保留。

- 模块源码：`../../src/modules/review-follow.ts`
- 浏览器测试：`../../test/unit/modules/review-follow.spec.ts`
- 双编辑器本地演示：本目录（`index.html` / `demo.ts` / `demo.css` / `webpack.config.cjs`）

---

## 1. 消息接口

调用方负责登记 `peerId` 对应的姓名与颜色，并在本地构造/转发消息。模块不连接网络服务。

```ts
interface ReviewSelectionMessage {
  /** 协作者稳定 id，例如 'jia' */
  peerId: string;
  /** 该 peer 当前显式打开的会话 id；换会话后旧消息全部失效 */
  sessionId: string;
  /** 会话内单调递增序号；每个新会话从 1（或任意首个值）重新计数 */
  seq: number;
  /** Quill 坐标的选区 { index, length }；坐标基于消息发出时的正文 */
  range: { index: number; length: number };
}
```

登记协作者（姓名/颜色）：

```ts
quill.getModule('reviewFollow').registerPeer('jia', {
  name: '甲 · 审阅人',
  color: '#dc2626', // 省略则从内置调色板按登记顺序取色
});
```

显式打开会话（同一 peer 先 open 才能收消息；重开会清空旧范围、重置 seq）：

```ts
const rf = quill.getModule('reviewFollow') as ReviewFollow;
rf.openSession('jia', 'session-1');
```

投递消息（返回 `true` 表示接受，`false` 表示被丢弃）：

```ts
const accepted = rf.receiveMessage({
  peerId: 'jia',
  sessionId: 'session-1',
  seq: 1,
  range: { index: 120, length: 48 },
});
```

### 会话与序号规则

1. peer 必须先 `registerPeer` + `openSession(peerId, sessionId)`，否则消息一律拒绝。
2. 同一会话只接受**严格递增**的 `seq`；重复或更小的 `seq`（迟到/乱序消息）被忽略。
3. `openSession(peerId, newSessionId)` 立即清掉该 peer 的旧装饰范围，seq 重新计数。
4. 消息里的 `sessionId` 与当前打开会话不一致时（旧会话迟到消息）直接无效，不影响当前范围。
5. 消息坐标是调用时刻正文的 Quill `{ index, length }`。之后正文的每次 Delta 变化都会
   同步映射已存范围：
   - 起点（`index`）**右偏**：边界处插入文本时起点随插入内容右移；
   - 终点（`index + length`）**左偏**：边界处插入文本时终点留在插入之前；
   - 折叠光标（`length === 0`）按**右偏**处理；
   - embed（图片/视频等）在 Delta 索引中**算一个单位**；
   - 范围被删除操作全部覆盖时，两端收敛到删除位置，收缩为该处的折叠光标；
   - 所有坐标都夹紧到文档长度内，装饰不会画到文档外。

## 2. 跟随与暂停

```ts
rf.follow('jia');   // 开始跟随甲：下一帧把甲选区的末端滚动进编辑器可见区
rf.follow(null);   // 停止跟随（装饰保留）
rf.pause();         // 手动暂停（装饰与范围仍继续更新）
rf.resume();        // 恢复：立即按当前最新位置布局/滚动，不重放旧消息
rf.removePeer('jia'); // 移除协作者及其装饰；若正在跟随他则同时取消目标
rf.getState();      // { targetPeerId, paused, status: 'idle'|'following'|'paused', peers }
rf.destroy();       // 移除模块创建的节点、样式与全部监听
```

自动暂停（`options.autoPause`，默认 `true`）的触发来源：

- 用户键入 / IME 组合开始：Quill `text-change` 且 `source === 'user'`；
- 在正文上按下指针（点击）；
- 本地选区移动：Quill `selection-change` 且 `source === 'user'`（`range` 非空）；
- 滚轮（`wheel` 且有 delta）或触摸移动（`touchmove`）。

以下情况**不会**误判为手动接管：

- 模块自己为跟随而设置 `root.scrollTop` 产生的 `scroll` 事件——scroll 监听只用于重定位装饰；
- `quill.updateContents(delta, 'api')` / `insertText(..., 'api')` 等 `source: 'api'` 的
  协作更新——范围照常映射，但不会暂停；
- 点击编辑器外的控制面板按钮导致的空选区事件（`range == null` 被忽略）。

暂停期间远端装饰、范围与序号校验照常工作；点「恢复」只跟随**当前最新**位置。

### 帧与过期结果

- 布局通过单个 `requestAnimationFrame` 合并：一帧内多条消息只发布当前状态的一次结果。
- 每次调度捕获 generation；切换跟随目标、切换/重开会话、移除目标或 `destroy()` 都会
  使旧帧失效并取消排队的 rAF——旧帧不可能再滚动或画回旧装饰。
- 装饰在正文更新（`text-change`）、`scroll`、`window resize` 与 `ResizeObserver`
  （编辑器/容器尺寸变化）后重新定位；字体就绪后也会补一次布局。

### 多行矩形与裁剪

跨行选区不使用 `Range#getBoundingClientRect()` 的单个大矩形，而是用
`Range#getClientRects()` 取得**每个真实行片段**的矩形分别绘制（自动换行的视觉行也各自成块），
并与编辑器滚动视口矩形求交裁剪，因此不会用一个大矩形盖住行间空白。

### 不污染文档数据

装饰层是 `quill.container` 内、`quill.root`（contenteditable）之外的独立
`div.ql-review-follow-layer`，不经过 Parchment/Scroll 的 mutation 处理：

- 不进入 `getContents()` / `getText()` / `getSemanticHTML()`；
- 不在 `quill.root.innerHTML` 中，剪贴板复制/转换拿不到装饰；
- 不产生 Delta，因此不进入历史栈（undo/redo 只涉及真实正文）。

### 样式钩子（class / data 属性）

| 选择器 | 含义 |
| --- | --- |
| `.ql-review-follow-layer[data-review-follow-layer]` | 每实例一个的装饰层（`pointer-events:none`，裁剪溢出） |
| `.ql-review-follow-peer[data-review-peer-id="…"]` | 每位协作者的装饰组 |
| `[data-review-kind="range"]` | 多行/选区的逐行矩形 |
| `[data-review-kind="caret"]` | 折叠光标竖条 |
| `[data-review-kind="label"]` | 姓名标签（内含 `.ql-review-follow-label-dot`） |
| `quill.container[data-review-follow-target]` | 当前跟随 peerId（无目标为 `""`） |
| `quill.container[data-review-follow-state]` | `idle` / `following` / `paused` |

模块会注入一份带 id `ql-review-follow-styles` 的样式表，并按文档引用计数；
`destroy()` 释放本实例的节点、监听、`ResizeObserver` 与样式引用。两个 Quill 实例
（同一页面两个编辑器）各自持有独立状态、装饰层与监听，互不影响。

### 选项

```ts
new Quill(el, {
  theme: 'snow',
  modules: {
    reviewFollow: {
      palette: ['#2563eb', '#dc2626', '#16a34a', '#d97706'],
      autoPause: true,   // 用户手势是否自动暂停，默认 true
      scrollMargin: 4,   // 目标末端距视口边缘的额外 px，默认 4
      onStateChange: (snapshot) => { /* 状态变化回调，可用于驱动 UI */ },
    },
  },
});
```

也可以直接 `new ReviewFollow(quill, options)`（测试与集成方常用）。

---

## 3. 启动双编辑器本地演示

演示是一个 webpack-dev-server 页面：左右两个独立编辑器，每个卡片都有
「跟随对象切换 / 暂停·恢复 / 插入正文(API) / 模拟甲的迟到消息 / 甲重开会话 /
发送新选区 / 移除协作者」控件与本地日志；所有消息在页面内构造，无网络服务。

在仓库根目录（已安装依赖后）：

```bash
npm run demo:review-follow -w quill
```

或在 `packages/quill` 目录：

```bash
npm run demo:review-follow
```

然后打开 <http://localhost:9082>（端口可用 `DEMO_PORT=9083 npm run demo:review-follow -w quill` 覆盖）。

如果尚未安装依赖：

```bash
# 仓库根目录
npm ci
# 运行浏览器测试还需要 Playwright Chromium（测试命令会指定 PLAYWRIGHT_BROWSERS_PATH）
PLAYWRIGHT_BROWSERS_PATH="$PWD/.cache/ms-playwright" \
  npx -w quill playwright install chromium
```

---

## 4. 运行浏览器单元测试

测试在真实 Chromium（Vitest browser + Playwright provider）中检查多行矩形、真实滚动、
本地选区/焦点/事件、主动暂停与恢复、Delta 映射（含 embed 与全删收缩）以及销毁后的迟到帧：

```bash
CI=1 PLAYWRIGHT_BROWSERS_PATH="$PWD/.cache/ms-playwright" \
  npm exec -w quill -- vitest run --config test/unit/vitest.config.ts \
  --no-typecheck.enabled test/unit/modules/review-follow.spec.ts
```

若从 `packages/quill` 目录运行，`$PWD/.cache/ms-playwright` 即
`packages/quill/.cache/ms-playwright`；浏览器需已安装到该路径：

```bash
PLAYWRIGHT_BROWSERS_PATH="$PWD/.cache/ms-playwright" npx playwright install chromium
```
