# 布局历史（Layout History）本地示例

这个目录是 GridStack 可选布局历史功能的**本地可打开示例页面**：

- 页面：[`../layout-history.html`](../layout-history.html)（仓库根的 `demo/layout-history.html`）
- 入口源码：[`main.ts`](./main.ts)
- 构建产物（已生成，可直接打开页面）：
  - `gridstack.css` —— 由 `../../src/gridstack.scss` 编译
  - `gridstack-history.bundle.js` —— 由 `main.ts` + `../../src/gridstack.ts` 用 rolldown 打成的 IIFE 经典脚本（`<script src>` 引入，`file://` 下也能运行）

页面里有**两个固定列数的既有子网格**（子网格 A：6 列；子网格 B：5 列），卡片中带有真实控件
（文本输入框、计数按钮）。可以：

1. 直接用鼠标在两个子网格之间拖动卡片，或拖动卡片右下角缩放 —— 一次拖动/缩放只记一步，
   包含碰撞被推开的卡片，以及根网格 ↔ 子网格之间的归属变化；
2. 用工具栏的 **↶ 撤销 / ↷ 重做** 按钮（按钮 `disabled` 状态与 `history.canUndo/canRedo` 同步）；
3. 观察撤销/重做后输入框的值、计数按钮的监听与计数都还在 —— 回放复用原面板元素和内容子树，
   不经过 `save/load` 重建；
4. 按 **① → ② → 撤销 → ③ → 撤销** 体验“独立摆放阻挡 → 撤销被拒绝（返回 `false`，整棵树不变）
   → 移开阻挡后同一步重试成功”的校验流程；
5. 页面底部/黑色日志区会打印根网格发出的 `historychange`（`reason` 为 `undo`/`redo`，
   并带 `canUndo`/`canRedo`）。

## 构建方式

需要 Node.js（本仓库在 Node 26 / npm 11 下验证；依赖已在仓库根通过 `npm ci` 安装）。
**整个过程不使用 Python。**

在仓库根目录执行：

```sh
npm install            # 若 node_modules 已存在可跳过
npm run build:history-demo
```

该脚本等价于：

```sh
sass --no-source-map src/gridstack.scss demo/layout-history/gridstack.css
rolldown demo/layout-history/main.ts \
  --format iife --name LayoutHistoryDemo --platform browser \
  --file demo/layout-history/gridstack-history.bundle.js
```

> 修改 `demo/layout-history/main.ts` 或 `src/layout-history.ts` / `src/gridstack.ts` 后，
> 重新运行 `npm run build:history-demo` 即可。

## 打开方式

构建完成后，**直接用浏览器打开文件**即可，无需启动任何服务器：

```sh
open demo/layout-history.html        # macOS（在你自己的终端里执行；沙箱内无法代为打开）
# 或在文件管理器中双击 demo/layout-history.html
```

页面通过相对路径加载同目录的 `gridstack.css` 与 `gridstack-history.bundle.js`，
IIFE 包不是 ES module，因此 `file://` 协议下不会被模块 CORS 策略阻挡。

如果更喜欢用静态服务器：

```sh
npx --yes serve demo                # 然后访问 http://localhost:3000/layout-history.html
# 或任意静态服务器指向仓库根，访问 /demo/layout-history.html
```

## 自动化测试

功能规格在仓库根的 `spec/layout-history-spec.ts`（jsdom + vitest，11 个用例，
覆盖一次拖动的碰撞、跨子网格往返、控件状态保留、独立摆放阻挡后重试、缩放、空操作、`run()` 合成等）：

```sh
./node_modules/.bin/vitest run spec/layout-history-spec.ts --reporter=verbose
```

## 用到的 API

```ts
const history = grid.enableHistory();   // 根网格调用；子网格调用会解析到同一根的 history

history.run(() => { /* 同步的 update / removeWidget(el, false) / DOM 重挂 / makeWidget */ });
history.undo();        // boolean：成功回放 true；忙/无步骤/校验失败返回 false 且不改树
history.redo();        // boolean
history.canUndo;       // getter
history.canRedo;       // getter

grid.el.addEventListener('historychange', (e) => {
  const { reason, canUndo, canRedo } = (e as CustomEvent).detail; // reason: 'undo' | 'redo'
});
```

约束（与任务范围一致）：仅支持固定列数、`mode: 'top' | 'float'` 的既有网格树；
子网格不自动创建/销毁；每步前后面板集合相同，不记录新增/删除面板；
未放进 `run()` 的程序调用不自动记历史；手势与 `run` 互不嵌套，进行中 `undo/redo` 返回 `false`。
