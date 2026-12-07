# 内容移动契约

在 mountEditor 返回对象新增 moveBlocks(direction)，direction 只能为 up/down，非法参数 TypeError；返回是否发生移动。沿用 app.undo()/redo()。工具栏增加 move-up/move-down，内容根监听 Alt+Shift+ArrowUp/ArrowDown。编辑区内有效选区的快捷键需 preventDefault；外部选区不接管。工具栏 pointerdown 不应让选区失焦或正向化。

流容器是编辑根、BLOCKQUOTE、UL、OL。仅处理 seed 正常笔记格式：流容器直接子项均为块元素（不含空白文本），列表子项为 LI；DIV/P 里的行内 B/I/SPAN/BR 不作为流容器，不处理表格或不可编辑岛。按 Range 的文档顺序确定受选内容，半开区间的结束位置若恰好在下一结构单元开头，就不包含下一单元；collapsed 使用光标所在单元。空段落 BR 是合法单元。然后取能包含所有受选内容的最深共同流容器，它的直接子元素就是此次移动的单位，覆盖的连续单位整体与相邻前/后一个单位交换。跨普通段落与列表时整个列表是一项；两个端点都在同一列表时以该层 LI 为项；子列表必须跟其 LI 一起走。不会跨所选流容器越界，也不合并、拆分列表或改变 OL 的 start/value 属性。

移动过程中保留所有原 DOM 节点身份、事件监听器与行内结构。移动后 Selection 的 anchor/focus 保持原节点和 UTF-16 偏移，包括反向选区与 collapsed；不能用全篇文本偏移猜位置。一次成功移动恰好一个撤销单位，undo/redo 恢复各自 HTML 与当时有方向的选区；历史还原允许重建节点。后续普通编辑仍可撤销，撤销后新移动应截断旧 redo。边界、编辑区外/跨编辑根选区、没有相邻单位时返回 false，不改 HTML、历史、preview 或选区。预览始终与 editor.getHTML() 一致，导出不残留临时书签。
