这是 Lexical 模型核心、官方 headless 和 history 的固定源码子集。上游说明见 UPSTREAM-README.md，许可证见 LICENSE。

使用 Node.js 20 或更新版本，执行 `node --test support/*.test.cjs`（也可单独运行 `support/baseline.test.cjs` 或 `support/move-contract.test.cjs`）。固定 esbuild-wasm 已随 support/vendor 提供，无需安装包；构建输出写到操作系统临时目录并自动清理。此入口不创建 DOM，也不验证浏览器布局或焦点。

support/runtime.cjs 只负责从真实源码构建和装载；support/utils-entry.ts 重导出真实 mergeRegister。基线演示真实节点移动、文本点身份，以及官方历史插件的撤销重做；move-contract 测试覆盖下面这套统一的节点移动选区契约。

## 节点移动的统一选区契约

`LexicalNode.insertBefore`、`LexicalNode.insertAfter` 和 `ElementNode.splice(start, 0, nodes)` 在搬移“已经在文档中”的节点时走同一套规则，应用不需要换用新的包装入口。仅插入全新节点、普通删除的既有行为保持不变；`insertBefore/insertAfter` 显式传 `restoreSelection=false` 时也保留原有含义（不调整选区）。

每次移动调用都以调用开始时的树为准，anchor 与 focus 分别处理：

- **文本端点**：随原文本节点一起移动，节点 key 与 UTF-16 offset 原样保留（含代理对中间的 offset）。
- **element 端点的跟随规则**：如果端点正好停在本次被移动的某个直接子节点后面，它会继续紧跟该子节点，并改写为指向该子节点的新父节点。
- **element 端点的留守规则**：其余 element 端点留在原父节点，按“源位置删除 + 目标位置插入”后的孩子次序重新计算 offset。同父移动不会重复计算删除或插入。
- **目标插入口的右亲和性**：恰好停在插入槽上的端点会落到本次插入内容之后；`splice` 一次插入多个节点时，整个数组是一个插入口，端点会越过整组新内容。
- 前向、反向和折叠选区同样适用；多个节点按传入数组的顺序排列。
- 父节点仍然存在但被搬空时，留守端点落在 offset 0；任何最终 offset 都不会超过该父节点的孩子数。
- 被搬移节点及其后代的 key、文本和格式全部保留。

移动发生在一次 `editor.update` 中。配合 `registerHistory` 与 `history-push` 标记时，选区是编辑器状态的一部分，因此 undo 会恢复移动前的树、key 与两端选区，redo 会恢复移动后的结果，而不只是在显示层补回光标。

### 使用例子

两个段落：第一段依次是加粗的 `AA` 和斜体的 `BB`，第二段是 `CC`。把 `AA` 移到 `CC` 前面时，原本停在 `AA` 后面的 element 端点会跟着 `AA` 走，而不是错误地停在 `BB` 后面。

```js
editor.update(
  () => {
    const aa = $getNodeByKey(aaKey);
    const cc = $getNodeByKey(ccKey);
    // 下面三种写法对已在文档中的节点产生等价的移动与选区结果
    cc.insertBefore(aa);
    // cc.insertAfter(aa);
    // secondParagraph.splice(0, 0, [aa]);
  },
  {discrete: true, tag: 'history-push'},
);
```

移动后第一段只剩 `BB`，第二段为 `AA, CC`；原来位于第一段 offset 1（`AA` 之后）的 element 端点变为第二段 offset 1（仍然紧跟 `AA`）。

## 与上游源码的差异

生产源码在以下位置承载上述契约，其余文件保持上游原样：

- 新增 `packages/lexical/src/LexicalMoveSelection.ts`：在调用开始时冻结移动描述、插入口与选区端点，并按统一规则重映射 element 端点。
- `packages/lexical/src/LexicalNode.ts`：`insertBefore` / `insertAfter` 在搬移已挂载节点时改用该契约，全新节点插入仍走原逻辑。
- `packages/lexical/src/nodes/LexicalElementNode.ts`：`splice` 记录整组插入口并在既有删除调整之后套用同一契约。
