# 乐观动作事务（Optimistic Action Transactions）

Unistore 3.5 新增了明确的**动作事务接口** `store.transaction()`：动作开始时立即提交乐观更新，异步完成 Promise 成功时写入确认值，失败时只撤回该事务**仍拥有的字段**。

核心保证：

1. **一次逻辑提交**：乐观写入、字段级回滚、成功确认各自只产生一次 state 提交、只通知一次订阅者。React / Preact 的 `connect` 因此一次只看到一帧，不会渲染“只回退了一半”的状态。
2. **字段级所有权**：每个事务记录它乐观修改的字段及其旧值。回滚时，只有当前写入者仍是该事务的字段才恢复；期间被用户 `store.setState()` 或较新事务改过的字段一律保留——不会把整个 state 恢复成开始时的快照。
3. **同动作多实例有序**：相同 `key` 的实例按启动顺序编号；较旧请求晚完成时，它的确认/回滚只作用于自己仍拥有的字段，无法覆盖较新实例的确认值。
4. **可取消**：返回的事务句柄带 `cancel()`；取消会中止（通过 `tx.signal`）、按同样的字段规则回滚、resolve `tx.promise` 并从 store 的活动事务注册表中移除，释放等待与簿记。
5. **向后兼容**：普通 `store.action(fn)` 的同步返回对象、返回 Promise 时 `then(apply)` 的行为完全不变；经 `connect(..., actions)` 绑定的动作若返回事务句柄，会被原样返回而不会被当成 state patch 合并。

- 核心实现：[`src/transaction.js`](../src/transaction.js)、[`src/index.js`](../src/index.js)
- 可执行的时间线脚本（Jest）：[`test/optimistic-timeline.test.js`](../test/optimistic-timeline.test.js)
- 单元/语义测试：[`test/transaction.test.js`](../test/transaction.test.js)
- React 绑定测试：[`test/react/optimistic.test.js`](../test/react/optimistic.test.js)
- Preact 绑定测试：[`test/preact/optimistic.test.js`](../test/preact/optimistic.test.js)

---

## 接口

```js
import createStore, { REMOVE } from 'unistore';

const store = createStore({ /* 初始 state */ });

const tx = store.transaction({
  key: 'saveDoc',                 // 可选：同一动作的实例身份，用于排序；默认每次唯一
  optimistic: { title: '保存中…' }, // 立即合并的乐观 patch；值为 REMOVE 表示删除字段
  promise: api.saveDoc(payload),  // 完成 Promise：resolve(确认patch) / reject(error)
  // 也可以传 thunk，拿到 { state, tx, signal, key }，便于接 AbortSignal：
  // promise: ({ signal }) => fetch('/doc', { method:'PUT', signal }).then(r => r.json()),
  confirm: (result, tx) => ({ title: result.title }), // 可选：把 resolve 值映射成 patch
  onSuccess: (result, tx) => {},  // 确认提交后
  onError: (error, tx) => {},      // 回滚提交后
  onCancel: (tx, reason) => {}     // 取消回滚后
});

tx.status;   // 'pending' | 'committed' | 'rolled-back' | 'cancelled'
tx.fields;   // 本实例乐观拥有的字段名
tx.seq;      // 同 key 内的实例序号（从 1 开始）
tx.signal;   // AbortSignal（环境支持 AbortController 时）
tx.promise;  // Promise<{ status, tx, value?, error?, reason? }>，永不 reject
await tx;    // 句柄本身 thenable，等价于 await tx.promise
tx.cancel('离开页面'); // 取消 + 字段级回滚 + 释放

store.activeTransactions();   // 仍在等待的事务句柄快照
store.cancelTransactions('saveDoc'); // 取消某 key 的全部实例（不传 key 取消全部）
```

也支持位置参数形式：

```js
store.transaction(
  state => ({ title: state.title + '…' }), // 乐观 patch（对象或 (state)=>patch）
  api.save(),                               // 完成 Promise 或 (ctx)=>Promise
  { key: 'saveDoc' }                        // 可选选项
);
```

删除字段使用导出的 `REMOVE` 哨兵（普通 `null`/`undefined` 仍是真实值，沿用 Unistore 既有语义）：

```js
import { REMOVE } from 'unistore';
store.transaction({ optimistic: { draft: REMOVE }, promise: api.save() });
```

---

## 完整例子：两个交错动作 + 一个直接编辑

场景：一个文档面板，state 有三个字段：

```js
const store = createStore({
  title: '季度报告', // 文档标题（动作 A、B 都会改）
  note: '初始备注',  // 备注（只有较旧的 A 改）
  summary: '初稿'    // 摘要（由用户直接编辑，任何动作都不拥有）
});
```

界面是 `connect(['title','note','summary'])` 连接的面板，渲染一行：

```
标题:<title> ｜ 备注:<note> ｜ 摘要:<summary>
```

时间线（与 `test/optimistic-timeline.test.js` 的实际输出一致）：

| 时点 | 事件 | store 状态 | 界面（connect 看到的一帧） |
|---|---|---|---|
| **t0** | 应用挂载，`connect` 首次渲染 | `{ title:'季度报告', note:'初始备注', summary:'初稿' }` | `标题:季度报告 ｜ 备注:初始备注 ｜ 摘要:初稿` |
| **t1** | 较旧动作 **A（实例 #1，慢请求，终将失败）** 开始，立即乐观写入 `title` 和 `note` | `{ title:'A 临时标题', note:'A 临时备注', summary:'初稿' }` | `标题:A 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:初稿` |
| **t2** | 用户**直接编辑摘要**：`store.setState({ summary:'用户手动补充：背景已更新' })` | `{ title:'A 临时标题', note:'A 临时备注', summary:'用户手动补充：背景已更新' }` | `标题:A 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:用户手动补充：背景已更新` |
| **t3** | 同一动作的较新实例 **B（#2，快请求，终将成功）** 开始，乐观覆盖重叠字段 `title` | `{ title:'B 临时标题', note:'A 临时备注', summary:'用户手动补充：背景已更新' }` | `标题:B 临时标题 ｜ 备注:A 临时备注 ｜ 摘要:用户手动补充：背景已更新` |
| **t4** | 较旧的 **A 晚到失败**（HTTP 500）。`title` 的当前所有者是 B → **保留 B 的临时值**；`summary` 是手动编辑 → 不动；只有 A 仍拥有的 `note` 在**一次回滚提交**中恢复 | `{ title:'B 临时标题', note:'初始备注', summary:'用户手动补充：背景已更新' }` | `标题:B 临时标题 ｜ 备注:初始备注 ｜ 摘要:用户手动补充：背景已更新` |
| **t5** | 较新的 **B 成功确认**，写入服务器值 | `{ title:'B 服务器确认标题', note:'初始备注', summary:'用户手动补充：背景已更新' }` | `标题:B 服务器确认标题 ｜ 备注:初始备注 ｜ 摘要:用户手动补充：背景已更新` |

关键观察：

- t4 的回滚**没有**把整个 state 恢复成 t0 快照——否则会丢掉 t2 的手动摘要和 t3 的 B 标题。它只提交了 `{ note: '初始备注' }` 一个 patch，因此 React/Preact 只渲染一帧，且这一帧里 B 的标题与恢复后的备注同时出现，不存在“回退了一半”的中间帧。
- 即使把 t4/t5 的完成顺序反过来（B 的确认先到、A 的失败后到），字段所有权同样保证 A 的回滚不会动 B 拥有的 `title`；而在“旧请求晚完成”的确认场景中，A 的 `{ title:'A 确认值' }` 会因为 `title` 已归 B 而被逐字段跳过，B 的服务器确认值不会被旧请求覆盖（见 `test/transaction.test.js` 的 *never lets a stale older completion overwrite a newer confirmed value*）。
- 订阅者在整个过程中恰好收到 5 次提交（t1–t5），加上挂载首帧，连接组件恰好渲染 6 次（React 测试断言 `Child` 调用次数为 6；Preact 测试断言逐帧序列完全一致）。

对应可运行代码（精简版，完整带断言版本见 `test/optimistic-timeline.test.js`）：

```js
import createStore from 'unistore';

const store = createStore({ title: '季度报告', note: '初始备注', summary: '初稿' });
const ui = s => `标题:${s.title} ｜ 备注:${s.note ?? '∅'} ｜ 摘要:${s.summary}`;
store.subscribe(s => console.log('render →', ui(s)));

const deferred = () => {
  let resolve, reject;
  const promise = new Promise((res, rej) => { resolve = res; reject = rej; });
  return { promise, resolve, reject };
};

// t1 —— A：旧实例，慢，失败
const dA = deferred();
const A = store.transaction({
  key: 'saveDoc',
  optimistic: { title: 'A 临时标题', note: 'A 临时备注' },
  promise: dA.promise
});

// t2 —— 直接编辑
store.setState({ summary: '用户手动补充：背景已更新' });

// t3 —— B：同动作的新实例，快，成功
const dB = deferred();
const B = store.transaction({
  key: 'saveDoc',
  optimistic: { title: 'B 临时标题' },
  promise: dB.promise
});

// t4 —— A 晚到失败
dA.reject(new Error('HTTP 500'));
await A.promise;                 // => { status: 'rolled-back', ... }
console.log(store.getState());   // { title:'B 临时标题', note:'初始备注', summary:'用户手动补充…' }

// t5 —— B 成功
dB.resolve({ title: 'B 服务器确认标题' });
await B.promise;                 // => { status: 'committed', ... }
console.log(store.getState());   // { title:'B 服务器确认标题', note:'初始备注', summary:'用户手动补充…' }
```

---

## React / Preact 组件：删除字段、失败重试、等待时卸载

`connect` 不需要任何改动——事务通过 store 的同一条 `setState`/订阅通道提交，连接组件自动看到一次逻辑提交。把事务放进 action 工厂即可（绑定后的 action 会原样返回事务句柄）：

```jsx
// React（Preact 写法相同，只需把 import 换成 'unistore/preact'）
import { Provider, connect } from 'unistore/react';
import createStore, { REMOVE } from 'unistore';

const store = createStore({ title: '原始标题', draft: '未保存草稿', error: '' });

const actions = store => ({
  saveTitle(state, title) {
    return store.transaction({
      key: 'saveTitle',                 // 同一按钮/动作的多次点击共享 key → 实例有序
      optimistic: { title: title + '…', error: REMOVE }, // 立即显示临时值并清掉旧错误
      promise: api.saveTitle(title),
      onError: err => store.setState({ error: err.message }) // 失败提示是一次独立的稳定提交
    });
  },
  removeDraft(state) {
    return store.transaction({
      key: 'removeDraft',
      optimistic: { draft: REMOVE },   // 立即删除字段，UI 显示 <deleted>
      promise: api.deleteDraft()       // 失败时 draft 原样恢复
    });
  }
});

const Panel = ({ title, draft, error, saveTitle, removeDraft }) => (
  <section>
    <h1>{title}</h1>
    <p>草稿：{draft === undefined ? '（已删除）' : draft}</p>
    {error ? <p role="alert">{error}
      <button onClick={() => saveTitle('原始标题')}>重试</button>
    </p> : null}
    <button onClick={() => saveTitle('新标题')}>保存</button>
    <button onClick={removeDraft}>删除草稿</button>
  </section>
);

const ConnectedPanel = connect(['title', 'draft', 'error'], actions)(Panel);

export const App = () => (
  <Provider store={store}><ConnectedPanel /></Provider>
);
```

### 失败重试

第一次请求失败 → 事务在一次回滚提交中把 `title` 恢复为 `原始标题`、移除乐观的 `error: REMOVE` 之外的临时字段；`onError` 写入错误文案（这是用户可见的稳定编辑，会被后续事务的所有权规则正常对待）。点击“重试”会用同一个 `key` 启动**新的事务实例**：乐观补丁再次生效，新请求成功后写入确认值。测试见 `test/react/optimistic.test.js` 的 *supports a retry button…* 与 `test/transaction.test.js` 的 *supports failure then retry…*。

### 组件在等待时卸载

`connect` 原本就在 `componentDidMount` 订阅、`componentWillUnmount` 调用 `store.unsubscribe(update)`，所以等待期间卸载组件后，事务随后的提交不会再触发该组件渲染，也不会有 “setState on unmounted component” 警告（React 测试用 `console.error` 间谍断言）。

如果业务上希望“离开面板就取消这次保存”，在包裹组件的 `componentWillUnmount` 里调用事务句柄的 `cancel()` 即可；取消会执行字段级回滚、resolve `tx.promise`、中止 `tx.signal` 并清空活动事务注册表：

```jsx
class Panel extends Component {
  this.tx = null;
  componentWillUnmount() {
    if (this.tx) this.tx.cancel('panel unmounted'); // 释放等待与事务簿记
  }
  render() {
    return <button onClick={() => { this.tx = this.props.saveTitle('x'); }}>保存</button>;
  }
}
```

React 与 Preact 各有一个对应测试（`…/react/optimistic.test.js`、`…/preact/optimistic.test.js` 的 *cancels the waiting transaction from componentWillUnmount…*）。

---

## 测试覆盖

运行全部源码级测试：

```sh
npx jest test/unistore.test.js test/transaction.test.js \
  test/react/react.test.js test/react/optimistic.test.js \
  test/preact/preact.test.js test/preact/preact-8.test.js \
  test/optimistic-timeline.test.js
```

新增/重点断言：

- `test/transaction.test.js`（19 项）：立即乐观提交与单次通知；成功确认；失败字段级回滚（含一次提交内多字段恢复）；等待期间手动 `setState` 同字段/异字段的保留；较新事务接管字段后旧事务失败的保留；旧请求晚完成不覆盖新确认；跨 key 同字段竞争；确认-only 字段在历史已结算事务后的写入与并发新事务干扰；`REMOVE` 删除与恢复；删除后被手动重建/新事务接管时不错误恢复；`cancel()` 的回滚、Promise 释放、AbortSignal、注册表清理与幂等；`cancelTransactions(key)`；失败→重试；普通 `action` 的同步/Promise/事务句柄返回兼容；订阅者第二参数的阶段描述符。
- `test/react/optimistic.test.js`（5 项）：逐帧精确序列（6 帧）与“无半回滚帧”；删除字段的乐观 UI 与恢复；重试按钮全流程；等待中卸载后的订阅释放与零额外渲染/零警告；`componentWillUnmount` 取消。
- `test/preact/optimistic.test.js`（4 项）：同样的逐帧序列、删除字段、卸载退订与停止渲染、卸载取消。
- `test/optimistic-timeline.test.js`：本文 t0–t5 时间线的可执行版本，并打印每个时点的 store 与 UI。
