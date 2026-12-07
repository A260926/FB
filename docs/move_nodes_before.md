# `move_nodes_before(ids, rowIndex)` — 批量可见行前移动

为 jsTree 增加的公开实例方法：把来自不同父节点（文件夹）的一组已加载节点，作为一个连续块，
一次移动到调用开始时用户指定的**可见先序行**之前。

- 实现位置：`src/jstree.js`（`$.jstree.core.prototype.move_nodes_before`，随实例原型链暴露，
  因此 `instance.move_nodes_before(...)` 与 `$('#tree').jstree('move_nodes_before', ...)` 都可用）。
- 测试：`support/batch-move.test.cjs`（运行 `node --test support/*.test.cjs`）。
- 不修改、不替代原有 `move_node`；原有接口与行为保持不变。

---

## 1. 接口

```js
const movedIds = tree.move_nodes_before(ids, rowIndex);
// 或
$('#tree').jstree('move_nodes_before', ids, rowIndex);
```

| 参数 | 类型 | 说明 |
| --- | --- | --- |
| `ids` | `Array<string|number|Object>` | 要移动的节点 id 或模型节点对象。按节点身份去重；只接受**当前实例中已加载**的节点，不会发起懒加载。传入空数组 `[]` 时直接返回 `[]`，不触发任何事件。 |
| `rowIndex` | `Number`（整数） | **调用开始时刻**整棵树的零基可见先序行号。合法范围 `0 .. visibleRowCount`（含端点）。`rowIndex === visibleRowCount` 表示追加到虚拟根 `#` 的子节点末尾。 |

### 返回值

- 成功：返回**实际搬动的顶层 id 数组**，顺序为调用前完整树先序遍历顺序（与传入数组顺序、折叠状态无关）。
  例如传入 `['b','a']` 而先序为 `a,b` 时返回 `['a','b']`。
- 空 `ids`：返回 `[]`，不发 `move_node` 事件。
- 任何校验/结构失败：返回 `false`，整组不提交，不发 `move_node` 事件；原因可通过
  `tree.last_error()` 查看（`plugin` 可能是 `core` / `unique` / `types`）。

---

## 2. `rowIndex` 的计数规则

`rowIndex` 是**可见行**的零基先序序号，不是 `children` 数组下标：

- 不计虚拟根 `#`；
- 不计 `state.hidden === true` 的节点，也不计其后代；
- 不计折叠节点（`state.opened` 为假）的后代；
- 计数在调用开始时一次性快照；绑定到具体节点对象后不再随删除/插入重新编号
  （明确避免“先删来源再用行号找目标”）。

被隐藏的兄弟仍保留在原 `children` 数组与 DOM 中，因此绝不能把可见行号直接当作某个
`children` 数组的下标。

### 规范示例

展开的 `P` 下有 `a、b`，展开的 `Q` 下有 `c`：

```
可见先序行：  P(0)  a(1)  b(2)  Q(3)  c(4)
模型结构：    P ├─ a
              └─ b
              Q └─ c
```

调用：

```js
tree.move_nodes_before(['b', 'a'], 4); // 行 4 绑定到 c；c 的真实父节点是 Q
```

- `ids` 去重后为 `[b, a]`；二者都是顶层来源，按调用前完整树先序排序为 `[a, b]`。
- 整组作为连续块插入 `c` 的真实父节点 `Q` 中、紧邻 `c` 之前。
- 结果：`P.children === []`，`Q.children === ['a','b','c']`，返回 `['a','b']`。

若把 `b` 隐藏，则可见行变为 `P,a,Q,c`（`b` 及其位置不再计数），此时行号 `3` 才绑定 `c`；
`c` 在 `Q.children` 中的数组下标仍然是 `0`。

### 追加到虚拟根末尾

```js
const n = visibleRowCount(tree);          // 调用前可见行数
tree.move_nodes_before(['a', 'b'], n);   // 等价于把整组放到 # 的 children 末尾
```

---

## 3. 去重、祖先重叠与排序

1. `ids` 按模型节点身份（规范化后的 id）去重；同一节点用 id 字符串或节点对象传入只算一次。
2. 同时包含祖先与后代时，**只搬祖先**；后代随祖先子树一起移动（其 `parents / children_d`
   会按与 `move_node` 相同的方式重写）。
3. 多个顶层来源按**调用前完整模型树的先序**排序——遍历所有已加载 `children`，
   包含 hidden 与折叠分支中的节点——与传入顺序、节点折叠状态无关。
4. 移动过程中保留：
   - 原模型节点对象引用（`tree.get_node(id)` 仍是同一对象）、`id`、`data`；
   - 各节点的 `state.opened`（展开/折叠状态）；
   - 完整选择集合（`_data.core.selected` 与各节点 `state.selected`），
     DOM 重绘后 `jstree-clicked` 与 `aria-selected` 由模型状态重建。

### 结构性拒绝（返回 `false`，无副作用）

- 来源含未知节点或虚拟根 `#`；
- `rowIndex` 不是范围内的整数（负数、小数、`NaN`、数值字符串、超过可见行数等）；
- 绑定锚点本身或其真实目标父节点落在任一搬动子树内（包括该顶层来源自身）；
- 目标父节点无法解析等内部不一致。

以上情况均**不会调用 `load_node`**，即不发起懒加载。

---

## 4. 先验证、后提交（整组事务）

一次调用严格分为三个阶段：

### 阶段 A：逐节点权限回调（看到的是调用前旧树）

对排序后的每个顶层节点依次走 jsTree 原有 `check('move_node', node, targetParent, finalPosition, more)`
校验链，因此：

- `core.check_callback` 仍按原有方式**逐个**决定是否允许 `move_node`；
- 回调执行期间模型尚未改动，回调里调用 `instance.get_node(...)` 读到的是**调用前结构**
  （例如 `p.children` 仍是 `['a','b']`、`q.children` 仍是 `['c']`）；
- 节点 `data.functions.move_node`、`check_callback: false`、对象式配置等核心规则同样生效；
- 传入的 `more` 为 `{ core: true, batch: true, is_multi: false, is_foreign: false }`
  （`batch` 仅用于让核心检查跳过单节点“已在目标位置”的位置等值守卫；对既有 `move_node`
  调用路径无任何影响）。

任意一个节点被拒绝：立即返回 `false`，不提交、不发事件。

### 阶段 B：按最终集合校验 unique / types

启用的 `unique` 与 `types` 不再只看调用前的单个兄弟数组，而是按**整组提交后的最终状态**判断：

- **unique**：在目标父节点的最终兄弟集合（含整组块及组内互相成为兄弟的节点）上比较规范化文本
  （遵守 `unique.case_sensitive` / `unique.trim_whitespace`）。因此“两个来源同名”或
  “来源与最终兄弟重名”会被整组拒绝，而不会出现每个单节点检查都通过、合在一起重名。
  失败写入 `last_error`：`plugin: 'unique'`、`id: 'unique_03'`。
- **types**：
  - `max_children` 按目标父类型规则与**最终子节点总数**比较（合组后超限即拒绝，`types_01`）；
  - `valid_children` 校验每个搬动节点的类型（`types_02`）；
  - `max_depth` 按每个搬动子树的高度与**最终祖先链**逐级判断（`types_03`）。

### 阶段 C：提交模型 + DOM，再发事件

全部校验通过后，在同一同步执行内：

1. 重写目标父 `children` 为最终顺序；从各旧父 `children` 移除本组顶层节点；
2. 按与 `move_node` 一致的簿记方式更新各祖先 `children_d`，以及跨父移动节点及其后代的
   `parent / parents`（同父重排不改动祖先链）；
3. 置 `force_full_redraw` 并调用 `redraw()`，一次性把真实 DOM 同步到新模型
   （隐藏节点保留 `jstree-hidden`，折叠后代仍不渲染，选择标记按 `state.selected` 重建）；
4. 按最终来源顺序逐个触发**原有 `move_node.jstree` 事件**。

因为模型与 DOM 在发事件前已整体提交，**第一个事件的监听者就能读到整组的新结构**。

任意拒绝时，父子关系、`parents/children_d`、选择、展开状态与 DOM 均不变，也不会产生
`move_node` 通知。

---

## 5. `move_node.jstree` 事件载荷

每个实际搬动的顶层节点发一个事件，字段与原 `move_node` 完全一致，取值分别描述
**提交后位置**与**调用前位置**：

| 字段 | 含义 |
| --- | --- |
| `node` | 原模型节点对象（已更新 `parent/parents`） |
| `parent` | 提交后的真实父节点 id（目标父） |
| `position` | 该节点在提交后目标父 `children` 中的下标 |
| `old_parent` | 调用前的直接父节点 id |
| `old_position` | 调用前在旧父 `children` 中的下标 |
| `is_multi` / `is_foreign` / `old_instance` / `new_instance` | 同实例批量移动，分别为 `false` / `false` / 当前实例 / 当前实例 |

示例（规范示例，`[b,a]` → 行 4）事件顺序为 `a`、`b`：

```js
tree.element.on('move_node.jstree', function (e, d) {
  // 第一个事件触发时，tree.get_node('q').children 已经是 ['a','b','c']
  console.log(d.node.id, d.parent, d.position, d.old_parent, d.old_position);
  // a q 0 p 0
  // b q 1 p 1
});
```

---

## 6. 使用示例

### 6.1 浏览器（jQuery + 本地 jsTree 源文件）

```html
<!doctype html>
<html>
<head>
  <meta charset="utf-8">
  <!-- 项目内未附带主题 CSS；如有 jsTree 主题样式可在此引入 -->
</head>
<body>
  <div id="tree"></div>
  <button id="move">把选中项移到第 5 个可见行前</button>

  <script src="vendor/dom/node_modules/jquery/dist/jquery.js"></script>
  <script src="src/jstree.js"></script>
  <script src="src/jstree.types.js"></script>
  <script src="src/jstree.unique.js"></script>
  <script>
    $('#tree').jstree({
      plugins: ['types', 'unique'],
      core: {
        data: [
          { id: 'p', text: 'P', state: { opened: true }, children: [
            { id: 'a', text: 'A' }, { id: 'b', text: 'B' } ] },
          { id: 'q', text: 'Q', state: { opened: true }, children: [
            { id: 'c', text: 'C' } ] }
        ],
        check_callback: true
      }
    });

    $('#move').on('click', function () {
      var ids = $('#tree').jstree(true).get_selected(); // 资源目录树的一组选中项
      // rowIndex 由 UI 基于调用开始时的可见行计算（0 基；等于可见行数表示追加到根末尾）
      var moved = $('#tree').jstree(true).move_nodes_before(ids, 4);
      if (moved === false) {
        console.warn('批量移动被拒绝：', $('#tree').jstree(true).last_error());
      } else {
        console.log('实际搬动的顶层 id（先序）：', moved);
      }
    });

    $('#tree').on('move_node.jstree', function (e, d) {
      console.log('moved', d.node.id, '->', d.parent, d.position,
                  '(old', d.old_parent, d.old_position + ')');
    });
  </script>
</body>
</html>
```

### 6.2 Node + jsdom（与 `support/tree.cjs` 相同的测试环境）

```js
const { tree } = require('./support/tree.cjs');

(async () => {
  const x = await tree([
    { id: 'p', text: 'P', state: { opened: true }, children: [
      { id: 'a', text: 'A' }, { id: 'b', text: 'B' } ] },
    { id: 'q', text: 'Q', state: { opened: true }, children: [
      { id: 'c', text: 'C' } ] }
  ]);
  const t = x.instance;

  x.el.on('move_node.jstree', (e, d) => {
    console.log(d.node.id, d.parent, d.position, d.old_parent, d.old_position);
  });

  const result = t.move_nodes_before(['b', 'a'], 4);
  console.log(result);                 // ['a','b']
  console.log(t.get_node('q').children); // ['a','b','c']

  x.close();
})();
```

### 6.3 权限回调读取旧树、拒绝整组

```js
const t = $('#tree').jstree(true);
t.settings.core.check_callback = function (operation, node, parent, position, more) {
  if (operation === 'move_node') {
    // 此时本批尚未提交：以下读取到的是调用前结构
    console.log('before commit:', t.get_node('p').children, t.get_node('q').children);
    return node.id !== 'b'; // 任一节点返回 false -> 整组回滚，返回 false，无事件
  }
  return true;
};
```

实际测试用例（含跨父/同父、祖先重叠、折叠/hidden 行定位、整组重名、容量/深度拒绝、
回调读旧树、事件读完整新树与 DOM/选择标记检查）见
[`support/batch-move.test.cjs`](../support/batch-move.test.cjs)。

---

## 7. 范围与兼容性

- 仅处理**同一实例中已加载**的节点；不跨树、不触发懒加载。
- 不处理搜索插件、排序插件、拖拽预览（DND）；这些插件若改变可见顺序/排序，
  `rowIndex` 的语义仍以调用开始时核心模型的展开/hidden 状态为准。
- 原有 `move_node(obj, par, pos, ...)` 的接口、参数、事件与行为完全保留；
  对核心 `check` 守卫的改动只在 `more.batch === true`（仅本方法传入）时生效。
- 运行全部测试：

```bash
node --test support/*.test.cjs
```
