原样MicroModal生产源码加文稿编辑应用。无npm安装或外部素材。
Node与系统Chrome：node tools/run.mjs baseline；node tools/run.mjs target。可用CHROME设置路径。
examples/index.html为可看页面，可静态服务或Chrome --allow-file-access-from-files方式打开。
生产源码与MIT许可证来自固定上游；应用、fixture和检查支架是作者创建。

## portalFocus（可选，默认 false）

打开后，对话框把 `body` 公共浮层宿主里的外置子树纳入自己的焦点范围。外置子树根用
`data-micromodal-portal="owner-id"` 声明逻辑归属，owner 按同一 document 的唯一 id 解析，
可位于对话框内或另一棵有效 portal 中；找不到 owner、成环或归到另一层的子树不会混入。

- Tab 按逻辑树深度优先：先 owner 自身及普通 DOM 后代，再遍历它拥有的 portal（同 owner 多个 portal 按文档顺序），portal 不在物理位置重复遍历；正反 Tab 在当前层循环，无候选时聚焦 `tabindex="-1"` 的对话框根。
- 用浏览器原生 `inert` 隔离逻辑范围之外的页面：公共 host 的静态按钮被隔离，host 与 portal 的物理祖先保留通行，仅路径外子树受限；最后一层关闭或 `removeModal` 后恢复库改过的 inert 原值，原本已 inert 的元素继续受限。
- portal 内关闭按钮与 Escape 同框内一样只关闭顶层且只处理一次；从 portal 打开下一层再关闭时，焦点回到仍属于恢复后范围的原控件，否则落到该层首个可聚焦节点。
- 增加、移除、重挂 portal 或修改 owner 后，在本轮 MutationObserver 工作及一个微任务检查点内更新范围、Tab 顺序与隔离；焦点若在失效 portal 中则退回顶层首个可用节点。
- 未开启 `portalFocus` 时完全沿用原物理后代行为，不做 inert 隔离。不涉及跨文档、Shadow DOM、正 tabindex 排序或关闭否决协议。

