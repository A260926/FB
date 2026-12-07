# Anchored terminal menu workspace

本仓库是精简过的 Blessed 0.1.81 运行时（MIT，含 `usr/` 下的 terminfo 数据），
**无需 `npm install`**，全部实现与测试只使用 Node 标准库。

工单场景（`fixtures/support-desk.json`）里，操作菜单是 Screen 的直接子
Box，而工单卡片可能位于嵌套 `Layout` 或可滚动 Box 中。新增的
`screen.anchorOverlay(overlay, anchor, options)` 让屏幕级菜单自动跟随
同屏普通组件的“本次实际绘制可见矩形”，不再需要手动猜坐标。

## 运行检查

```sh
node task_support/run.cjs baseline   # 原有布局/绘制/鼠标基线
node task_support/run.cjs checks    # 仅运行 test/anchored-overlay.cjs 的三组用例
node task_support/run.cjs target    # baseline + 固定消费者 + 新测试 + 示例 --replay
node task_support/baseline.cjs       # 单独跑基线脚本
node task_support/consumer.cjs       # 固定的生产 API 消费者
node test/anchored-overlay.cjs       # 直接运行测试（本地打印逐条结果）
node examples/anchored-overlay.cjs            # 真实终端交互演示
node examples/anchored-overlay.cjs --replay   # 无终端的确定性重放，末尾输出 ANCHOR_DEMO_OK
```

`task_support/screen.cjs` 用 `PassThrough`/`Writable` 建立真实 Blessed
Screen 与内存终端流：`createScreen(cols, rows)` 返回 `{ screen, input,
output, chunks, resize(w,h), close() }`，`cells(screen)` 读取真实单元格
缓冲区（`screen.lines`），`mouse(screen, x, y, action?)` 直接向 Program
发出真实鼠标事件。

## API

```js
const unbind = screen.anchorOverlay(menuBox, ticketCard, {
  side: 'bottom',   // 可选：'bottom'（默认）或 'top'
  gap: 0            // 可选：非负整数，终端格，默认 0
});
```

- `overlay`：必须是**当前 Screen 的直接子组件**（通常是 `blessed.box`
  菜单）。它仍然挂在 `screen.children` 里，但渲染时由锚点绑定流程统一
  定位并在普通组件之后绘制。
- `anchor`：必须已经接在**同一 Screen 的普通组件树**中（可以在嵌套
  `Layout`、滚动 Box 或更深的容器内）。绑定发生时不要求已经 render 过；
  位置在每次 `screen.render()` 时按最新布局计算。
- 返回值：**幂等的解绑函数**。重复调用安全；同一 overlay 再次绑定会
  替换旧绑定，旧解绑函数对新绑定是 no-op，不能解除新绑定。

### 定位规则（每次 render）

1. 先完成全部普通组件的布局与绘制（普通树中每个组件每帧只 render 一次，
   绑定不会额外调用任何普通组件的 `render`）。
2. 取锚点在**这一帧实际绘制的可见矩形** `anchor.lpos`：已被滚动祖先
   裁掉的部分不在矩形内（`_getCoords` 的滚动裁剪结果），隐藏/脱树/完全
   裁掉时该 `lpos` 不存在。
3. 菜单外框左边始终对齐锚点可见矩形左边；`gap` 以终端格计：
   - `side: 'bottom'`：菜单顶边 = `anchor.yl + gap`；
   - `side: 'top'`：菜单顶边 = `anchor.yi - menuHeight - gap`。
4. 首选侧不能完整容纳菜单、而另一侧可以时，自动翻到另一侧；两侧都放不
   下时保留首选侧，并把左上角夹进屏幕（`clamp`）。菜单比屏幕大时该轴
   夹到 `0`，即从 0 开始被屏幕裁剪。
5. 菜单**只受屏幕裁剪**，不受锚点祖先（如滚动 Box）裁剪：菜单是 Screen
   直接子组件，锚点祖先的裁剪不会作用到菜单。

### 校验与 TypeError

以下情况抛 `TypeError`，且**不修改任何已有绑定**（包括同 overlay 的旧
绑定）：

- `overlay` 不是组件，或不是该 Screen 的直接子组件；
- `anchor` 不是组件、不属于本 Screen，或尚未接入本 Screen 树；
- `options` 不是对象，`side` 不是 `'bottom'|'top'`，或 `gap` 不是
  非负整数；
- `anchor` 是任何当前已绑定浮层本身或其后代；
- `anchor` 是本次 `overlay` 本身或其后代（绑定后该 overlay 成为浮层）；
- 绑定 `overlay` 会使某个**已有绑定的锚点**变成浮层后代（例如把另一个
  绑定所用锚点的容器本身绑成浮层）。

## 绑定的生命周期

- **建立**：`anchorOverlay()` 校验通过后，在 Screen 上登记一条按绑定先后
  排序的记录，并快照 overlay 绑定前的手动定位（`position.left/right/
  top/bottom`）。同一 overlay 重复绑定会移除旧记录、保留最初的手动快照，
  并把新记录放到绑定顺序末尾。
- **每帧跟随**：`Screen.prototype.render()` 的流程变为
  1. 清除各活动 overlay 上一帧的外框（含其子组件）在单元格缓冲中的旧
     矩形——普通树随后的绘制会补回被旧菜单盖住的普通内容；
  2. 按原顺序渲染全部**普通子组件**（跳过活动 overlay），分配深度优先
     绘制序号；
  3. 按绑定顺序解析锚点可见矩形、计算位置、写回 overlay 的
     `position.left/top` 并渲染 overlay 及其子组件；
  4. `dockBorders`、`draw()` 差异输出等原有步骤不变。
  因此 Layout 重新换行、父级滚动、终端缩放（Program resize 会
  `alloc()+render()`）、锚点 hide/show 或 detach 后，下一次 render
  立即更新菜单与旧区域，不需要第二次整屏刷新，也没有应用层移动监听。
- **锚点不可见**：锚点或其祖先 `hidden`/`detached`、或被滚动祖先完全
  裁掉时，本帧不渲染菜单，并删除菜单整棵子树的 `lpos`：旧像素已在帧
  首清除，鼠标命中循环因找不到 `lpos`（以及 `visible` 链）而不会命中
  菜单或其子组件。锚点重新 `show`、滚回可见区或重新 `append` 回原
  Screen 后，下一帧自动恢复到正确位置。
- **菜单自身的 hidden**：`menu.hide()/show()` 的状态完全由应用保留；
  锚点恢复不会自动 `show` 一个被用户隐藏的菜单。隐藏菜单的子组件也会
  因 `visible` 祖先链被鼠标循环跳过。
- **层叠与命中顺序**：活动浮层按“最新有效绑定”的先后在全部普通组件
  之后绘制，后绑定的覆盖先绑定的；overlay 子树的绘制序号大于普通树，
  Program 鼠标分发前用 `helpers.hsort` 按序号降序排列 `clickable`，所以
  画面最上层的可见组件最先收到坐标事件并 `break`——子组件与重叠菜单的
  命中顺序与最终画面一致。
- **解绑**：调用对应解绑函数会从绑定列表移除该记录、把 overlay 的
  `position` 四个边值恢复为绑定前快照，并立即清除最后一次锚定绘制的
  区域（含子组件）。此后该 Box 作为普通 Screen 子组件按手动定位正常
  渲染；重复调用幂等。被替换的旧解绑函数因记录已不在列表中而成为
  no-op。
- **替换绑定**：同一 overlay 用新锚点/新 options 再绑时，旧记录失效、
  旧解绑函数不能解除新绑定；下一帧起菜单按新绑定定位，旧位置由帧首
  清理与普通树重绘消除，不残留旧字符。
- **不使用接口的控件**：没有任何绑定记录时，render 流程与原版完全一致；
  既有控件、`baseline.cjs` 与 `consumer.cjs` 的行为保持不变。

实现位于 `lib/anchor-overlay.js`（几何/校验/帧协调）与
`lib/widgets/screen.js`（`Screen#anchorOverlay` 与 render 第二遍浮层
通道）。测试见 `test/anchored-overlay.cjs` 的 `cases.frame`、
`cases.visibility`、`cases.stacking`；可交互/可重放示例见
`examples/anchored-overlay.cjs`。
