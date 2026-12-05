# Sortable 虚拟列表适配模式（Virtual Adapter Mode）

本目录的 `feature.test.cjs` 是该模式的集中回归（`node task_support/feature.test.cjs`，
13 个场景，全部通过）；可运行的双列示例见 `virtual-demo.html`（浏览器直接打开，
或在仓库根目录起一个静态服务器后访问 `task_support/virtual-demo.html`）。

实现位于仓库根目录的 UMD 组件 `../Sortable.js`（`task_support/baseline.cjs` 与
`feature.test.cjs` 都 `require` 它），同一份引擎也已同步到规范源码 `../src/Sortable.js`。
不依赖任何额外的虚拟列表框架。

---

## 1. 解决的问题

普通 Sortable 以 `dragEl` 这个 **DOM 节点**作为整次拖动的身份：拖动过程中直接
`insertBefore/appendChild` 移动节点，落点用 `index(dragEl)`（DOM 中的第几个孩子）
计算。

虚拟列表只有一个窗口的条目在 DOM 里，滚动时渲染器会：

1. 把拖动态条目滚出窗口（`getNode(key)` 变 `null`）；
2. 把同一个 `<li>` 节点**回收（recycle）**给另一个稳定 key（节点上的绑定被改写）。

此时 `dragEl` 已经不再代表被拖的条目，普通路径会把错误的节点当成交付对象，
落点也会退化成“DOM 第几个孩子 + 窗口起点”。

虚拟适配模式显式开启后，Sortable 在整次拖动中以应用提供的**稳定条目 key**为身份：

- 预览（fallback 的 ghost 是拖动开始时对原节点的 `cloneNode`）始终表示原条目，
  原节点被回收也不影响预览；
- 落点按**全局逻辑序列 + 适配器提供的逻辑偏移**计算，支持不等高条目；
- 滚动/边缘 AutoScroll 产生的滚动帧会重新计算全局落点；
- 窗口渲染是异步的，请求带单调 token，**较早窗口的晚到完成不会把落点拉回旧窗口**；
- Sortable 不自行移动适配器管理的节点，提交时只调用一次
  `adapter.move(key, targetList, beforeKey)`，由应用真正改数据；
- 原生拖拽（HTML DnD）与 fallback 指针（Pointer Events）两条路径共用同一套引擎。

范围限定为**垂直方向、单项、指针拖动**。

---

## 2. 如何开启

给某个 Sortable 传入 `virtual`（或别名 `virtualAdapter`）适配器对象即可：

```js
const sortable = new Sortable(document.getElementById('left'), {
  direction: 'vertical',
  group: { name: 'board' },        // 原有的 group pull/put 规则继续生效
  animation: 150,
  virtual: leftAdapter             // 见第 3 节契约
});
```

不传 `virtual` 的所有既有列表走原来的节点路径，行为与 1.15.7 完全一致
（`task_support/baseline.cjs` 与 `feature.test.cjs` 的兼容性场景覆盖这一点）。

双列（或多列）场景的推荐做法是：**每个列一个适配器对象，它们共享同一个数据仓库**，
`move` 是同一个仓库变更函数。这样 `move(key, targetList, beforeKey)` 里的
`targetList` 就是目标列的 `listId`。

---

## 3. 适配器契约

适配器是一个普通对象（也兼容若干别名，见末尾“别名”）。所有方法由应用实现，
Sortable 在拖动生命周期内调用。

| 成员 | 签名 | 必需 | 语义 |
| --- | --- | --- | --- |
| `listId` | `string` | 推荐 | 本列的稳定标识；缺省时用 `el.id`，再缺省生成 `virtual-list-N`。`move` 的第二个参数就是它 |
| `getKeys()` | `() => string[]` | ✅ | 本列**完整逻辑 key 序列**（不是当前 DOM 窗口里的 key）。数组顺序即逻辑顺序；应用的数据源数组本身可以直接返回 |
| `getStartIndex()` | `() => number` | 推荐 | 当前 DOM 窗口第一个逻辑条目的全局下标（渲染器维护的窗口起点）。引擎用它观测窗口；落点计算不依赖它 |
| `getNode(key)` | `(key: string) => Element \| null` | ✅ | key → 当前绑定的 DOM 节点；条目滚出窗口时返回 `null` 是**正常**的，不代表删除 |
| `getKey(node)` | `(node: Element) => string \| null` | ✅ | 当前节点 → 它此刻绑定的 key（节点回收后会返回新 key）。拖动开始时用它从按下的节点解析稳定 key |
| `getOffset(keyOrIndex)` | `(key: string \| number) => number` | ✅ | 条目顶部在本列**逻辑内容坐标系**中的偏移（px），即此前所有条目高度之和。允许不等高；传 key 或全局下标都应能返回。`getOffset(keys.length)` 应返回总高度 |
| `renderRange(start, end)` | `(start: number, end: number) => Promise<void>` | ✅ | 请求渲染全局下标区间 `[start, end)`（含少量 overscan 由 `overscan` 配置）。返回的 Promise resolve 表示窗口 DOM 已更新。Sortable 用 per-list 单调 token 丢弃过期请求的完成回调 |
| `move(key, targetList, beforeKey)` | `(key: string, targetList: string, beforeKey: string \| null) => void \| Promise` | ✅ | **唯一的数据提交入口**：把 `key` 移动到 `targetList` 中 `beforeKey` 之前；`beforeKey === null` 表示放到目标列末尾。应用在此修改自己的数据模型并重新渲染。Sortable 对一次提交只调用一次 |
| `overscan` | `number` | 可选 | 渲染窗口在可视区之外多取的条目数，默认 `0` |
| `scrollEl` | `Element` | 可选 | 实际滚动容器；缺省用 Sortable 根元素 `el`（即根 `<ul>` 自身 `overflow:auto` 的常见结构） |
| `itemHeight(key, index)` | `() => number` | 可选 | 适配器无法从 `getOffset` 推出高度时的兜底 |
| `hasKey(key)` | `() => boolean` | 可选 | 删除探测；缺省时引擎用 `getKeys().includes(key)` 判断 |

### 3.1 落点如何计算（为什么不能用 DOM 第几个孩子 + 固定 start）

每次指针/滚动/渲染完成后的评估，引擎：

1. 用列表视口 rect 与 `scrollTop` 把指针 `clientY` 换算成逻辑内容坐标
   `contentY = clientY - rect.top + scrollTop`；
2. 用 `getOffset` 取每个逻辑条目的 `[top, bottom]`（高度来自相邻偏移之差，
   或已渲染节点的实际高度），以条目中点为界得到全局插入边界 `boundary`；
3. `beforeKey = keys[boundary]`（越界为 `null`）；
4. 换算成提交后的全局 `newIndex`：同列移动时扣除被拖 key 当前位置的影响，
   跨列时就是目标列边界下标。

整个过程不读取“DOM 里有几个孩子”，因此节点被回收、窗口只渲染一段、条目高度
不一致都不会改变落点的全局含义。

### 3.2 渲染请求的顺序保证

引擎在落点变化或滚动帧后，按视口与逻辑偏移算出需要的 `[start,end)`，
仅在区间变化时调用 `renderRange`，并为每个列表维护递增 token：

- 新请求发出后，旧 Promise 即使晚 resolve，其回调也会因 token 不匹配被忽略，
  不会用旧窗口重新评估落点；
- 最新请求 resolve 后，引擎用**最近一次指针坐标**再评估一次以收敛，但落点仍由
  逻辑偏移决定，与 DOM 窗口无关。

测试 `multi-window scroll: late old-window render cannot regress global landing`
用两个可控 Deferred 验证了“后请求先完成、早请求晚完成”时落点始终停在深窗口。

---

## 4. 拖动生命周期、事件与提交/取消

### 4.1 身份与索引

- `pointerdown`/`dragstart` 命中条目后，引擎通过 `getKey(node)`（或节点的
  `data-key`/`data-id`）解析 `dragKey`，并把内部 `oldIndex` 改写为该 key 在
  `getKeys()` 中的**全局下标**。
- 会话期间所有 Sortable 事件都额外携带：
  - `evt.key` / `evt.itemKey`：被拖条目的稳定 key；
  - `evt.oldKey`：同上（开始身份）；
  - `evt.newKey`：当前落点的 `beforeKey`（末尾为 `null`）；
  - `evt.oldIndex` / `evt.newIndex`：**全局逻辑下标**（`oldDraggableIndex`/
    `newDraggableIndex` 同步为全局值）。

事件序列与普通模式保持同构：`choose → start →（若干 change）→ unchoose →
add/remove/sort（跨列）或 update/sort（同列）→ end`。应用既可以用
`onStart/onChange/onEnd/...` 回调，也可以在列表根节点上监听同名 DOM 事件。

### 4.2 提交（commit）

触发提交的入口：fallback 的 `pointerup`/`mouseup`/`touchend`，原生路径的
document `drop`。

- 若最后落点相对起点发生了变化（列不同，或提交后全局下标不同），Sortable
  **只调用一次** `adapter.move(dragKey, targetListId, beforeKey)`；
- 若落点就是原位置，则不调用 `move`（与普通列表 `newIndex === oldIndex` 不触发
  `update` 的语义一致），仍然派发 `end`；
- `move` 可以返回 Promise；引擎会在其 settle 后完成终态事件与清理（同步实现时
  事件在调用栈内派发）。测试通过 `sortable._virtualCommitPromise` 等待提交完成。

Sortable 自身**不会**把任何占位节点/暂存序列写进应用数据；数据变更只发生在
`move` 内。

### 4.3 取消（cancel）

以下情况按取消处理，**不调用 `move`、不改应用数据**，并清理 ghost、监听与定时器：

- fallback：`pointercancel` / `touchcancel`；
- 拖动中按 `Escape`（引擎在 `ownerDocument` 上注册 `keydown`，会话结束即移除）；
- 原生路径：`dragend` 触发且此前没有 `drop`（如 Esc 或在投放目标外释放）；
- 插件 `drop` 阶段调用 `event.cancel()`（`Sortable.eventCanceled`）。

`end` 事件带 `evt.virtualCanceled === true`，`newIndex` 回到 `oldIndex`。
回归场景覆盖了 pointercancel、Escape、原生 dragend-without-drop 三种取消。

### 4.4 拖动中条目被应用删除

如果某次评估/渲染完成后发现 `hasKey(dragKey)` 为 false（或 `getKeys()` 不再包含
该 key），引擎立即结束本次拖动并清理：移除 ghost、解绑本会话的 scroll/keydown/
指针监听、清空会话，派发带 `evt.virtualDeleted === true` 的 `end`，**不调用
`move`，也不会为了重建该 key 再请求渲染**。测试
`item deleted during drag ...` 验证了删除后 `move` 次数为 0、序列不含该 key、
且没有新的渲染请求。

---

## 5. 与既有 group / onMove / AutoScroll 的关系

- **group pull/put**：跨虚拟列评估时，引擎沿用原有的
  `source.options.group.checkPull(targetSortable, sourceSortable, dragNode, evt)`
  与 `target.options.group.checkPut(...)`；`group: { name }` 同组默认互通，
  `pull:false`、`put:false`、函数式 pull/put、`pull:'clone'` 等规则语义不变。
  被拒绝的目标不会更新落点，提交回退到最后一个有效目标（通常是起点），因此不会
  产生指向拒绝列的 `move`。
- **move 拒绝**：每个候选落点都会走原有的 `onMove(fromEl, toEl, dragEl,
  dragRect, targetEl, targetRect, event, willInsertAfter)` 机制——既派发冒泡的
  `move` 事件，也调用源 Sortable 的 `options.onMove`；返回 `false` 即拒绝该落点，
  保留上一个有效落点。虚拟模式传入的 rect 是按逻辑偏移构造的逻辑矩形。
- **AutoScroll**：仓库自带并默认挂载的 AutoScroll 插件在指针位于滚动容器边缘时
  滚动 `scrollEl`；滚动会产生真实 `scroll` 帧，引擎在每个虚拟列的滚动元素上挂了
  会话级 `scroll` 监听，用最近指针坐标重新计算全局落点并请求新窗口。提交/取消时
  插件与引擎的 interval、监听全部清除（测试用“提交后滚动位置冻结 + document
  监听快照归零”验证无残留）。
- **原生与 fallback 两条路径**：`forceFallback:false`（且环境支持
  `draggable`）走原生 `dragstart/dragover/drop/dragend`；`forceFallback:true`
  或不支持原生时走 Pointer/Mouse/Touch + 50ms `elementFromPoint` 模拟。两条路径
  在虚拟模式下都汇入同一个 `virtualHandleDragOver/virtualHandleDrop`。

---

## 6. 双列示例的适配器写法（完整可运行版见 `virtual-demo.html`）

```js
const model = {
  L: { keys: Array.from({ length: 80 }, (_, i) => `L-${i}`), heights: [...] },
  R: { keys: Array.from({ length: 80 }, (_, i) => `R-${i}`), heights: [...] }
};
const owner = new Map(); // key -> listId

function recompute(list) {
  list.offsets = [0];
  for (const h of list.heights) list.offsets.push(list.offsets[list.offsets.length - 1] + h);
}

function createAdapter(listId, el, renderer) {
  const list = model[listId];
  return {
    listId,
    getKeys: () => list.keys,
    getStartIndex: () => renderer.windowStart,
    getNode: (key) => renderer.nodeByKey.get(key) || null,
    getKey: (node) => renderer.binding.get(node) || null,
    getOffset: (k) => typeof k === 'number' ? list.offsets[k] : list.offsets[list.keys.indexOf(k)],
    renderRange: (start, end) => renderer.requestRange(start, end), // 返回 Promise
    move(key, targetList, beforeKey) {
      // 1) 从源列删除
      const fromId = owner.get(key);
      const from = model[fromId];
      from.keys.splice(from.keys.indexOf(key), 1);
      recompute(from);
      // 2) 插入目标列 beforeKey 之前（null = 末尾）
      const to = model[targetList];
      let j = beforeKey == null ? to.keys.length : to.keys.indexOf(beforeKey);
      if (j < 0) j = to.keys.length;
      to.keys.splice(j, 0, key);
      recompute(to);
      owner.set(key, targetList);
      // 3) 重新渲染受影响的窗口（应用数据已变更）
      renderer.refresh();
      otherRenderer.refresh();
    }
  };
}

new Sortable(leftEl,  { direction: 'vertical', group: { name: 'board' }, virtual: createAdapter('L', leftEl, leftRenderer) });
new Sortable(rightEl, { direction: 'vertical', group: { name: 'board' }, virtual: createAdapter('R', rightEl, rightRenderer) });
```

渲染器用固定节点池（例如 12 个 `<li>`）在 `applyRange(start,end)` 中把池节点
依次绑定到 `keys[start..end)`，并写入 `data-key` 与逻辑高度；滚动时按
`scrollTop` + 偏移计算可见区间。这正是 `feature.test.cjs` 中 `VirtualWorld`
（可控 Promise、可控滚动帧、节点回收）和 `virtual-demo.html` 中渲染器的做法。

---

## 7. 普通列表兼容性

- 只有显式传入 `virtual`/`virtualAdapter` 且通过契约校验（必须有
  `getKeys/getOffset/renderRange/move`）时才进入虚拟引擎；缺少必需成员会在构造时
  抛出带 `Sortable[virtual]:` 前缀的错误。
- 普通列表的所有代码路径（节点插入、动画、插件、事件、store、多拖/交换/溢出）
  原样保留；虚拟分支只在 `_onTapStart` 之后的少数生命周期点提前分流，
  `virtualSession` 为 `null` 时这些分支全部短路。
- `task_support/baseline.cjs`（最小 DOM 桩下构造/销毁、监听计数）与
  `feature.test.cjs` 第 13 个场景（真实几何桩下普通列表完成一次 legacy 重排、
  触发 `onUpdate`、DOM 顺序改变）共同守护兼容性。

## 8. 回归覆盖与运行

```bash
node task_support/baseline.cjs     # 期望: SORTABLE_SOURCE_BASELINE_OK
node task_support/feature.test.cjs # 期望: 13/13 scenarios passed, FEATURE_TEST_OK
```

`feature.test.cjs` 自带确定性 DOM/布局 harness（无 jsdom、无虚拟列表框架），
覆盖：节点回收后预览身份、早窗口晚完成的乱序 Promise、跨列接受/`put:false`/
`pull:false`/`onMove=false` 拒绝、pointercancel/Escape/原生 dragend 取消、
拖动中删除条目、原生 DnD 提交与取消、边缘 AutoScroll 滚动帧与定时器/监听清理、
move 调用次数（提交恰好 1 次、取消/拒绝/删除 0 次）、最终逻辑序列与事件
globalIndex/key、销毁后残留监听。

### 适配器方法别名（便于对接既有命名）

`virtual` 对象除规范名外还接受：`virtualAdapter` 选项名；`keys`（数组或函数）；
`getKeySequence`；`getWindowStart`/`startIndex`/`windowStart`/`start`；
`nodeOf`/`resolveNode`；`keyOf`/`resolveKey`；`offset`/`getLogicalOffset`/
`getLogicalOffsetAt`；`renderWindow`/`render`/`requestRenderRange`；
`commitMove`；`containsKey`；`scroller`；`list`/`id` 作为 `listId` 来源。
事件上除 `key/oldKey/newKey` 外同时带 `itemKey`。
