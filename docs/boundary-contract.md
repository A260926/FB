# 外部手势关闭接口

新增 `createBoundaryManager({document})`，返回 `register({id,parentId=null,roots,onDismiss})` 和 `dispose()`。roots 是同一 document 内已连接的 Element 非空数组；一层可有多个物理根，包括触发按钮。注册返回 `{update({parentId,roots}),dispose()}`，update 只替换提供的项，保持原栈序。注册成功的先后决定从上到下的顺序，最近注册在最上层，parentId 不改变顺序。重复活动 id、未知 parentId、环和非法 roots 抛 TypeError 且保持原状态；dispose 后 register 抛 TypeError。空 parentId 用 null 表示。handle.dispose 与 manager.dispose 幂等，父 handle 移除时连同其全部逻辑后代移除。

逻辑内部：实际命中的元素位于某层任一 root，或其任意逻辑后代的 root 内，则对该层算内部。roots 之外的共享 portal host 本身不属于任何层。若多个无亲缘层的 roots 物理相互包含，分别按各自规则判断，不通过 portal host 自动合并归属。不要求 Shadow DOM、iframe 或跨 document。

只处理 button=0 的 pointerdown/pointerup；mouse、touch、pen 均按 pointerId 独立配对。不要用 isPrimary 过滤第二根触点。每次按下冻结活动层实例和栈顺序，记录相对于各实例的内部/外部状态；更新父关系或 roots 会使该层和其旧、新祖先以及逻辑后代在已等待手势中的资格失效，其他无关分支继续有效。移除的实例不能复活，同 id 新注册得到新资格。抬起对剩余起始资格重新判断其当前内部/外部，选择冻结顺序中首个两端均外部的实例，调用一次 `onDismiss({id,pointerId,reason:'outside-pointer'})`；回调不必主动移除层，但本次不再调用其他层。先结束当前指针记录再进入用户回调。没有有效 pointerdown 的 up 无效果。此规则允许两个不同pointer先后各关闭一层，互不覆盖。

两端都使用 document.elementFromPoint(clientX,clientY) 得到的实际命中元素，超出视口或无命中视为外部，不能依赖 event.target 或 capture 后的 composedPath。仅在 document 的捕获阶段监听，不阻止默认行为、不停止原生传播、不重派任何事件；后代 stopPropagation 不会丢掉按下记录。pointercancel 清除该 pointerId，window blur 清除全部，manager.dispose 移除监听并清空记录。pointer capture 的取得和释放本身不取消手势。

工作台 mountWorkbench 的现有 open/close/destroy 保持可用，接入 manager 后根菜单与子菜单按 store.parentId 注册。每次渲染后以实际 portal article 为 roots，只有根变化才 update，避免无变化重绘取消手势。父菜单关闭时清理全部后代注册，destroy 清理整个manager。普通按钮仍通过原生 Preact事件工作。

新增 tests/boundaries.test.mjs 默认导出 async function，通过 tools/harness.mjs 的 scenario 注册 ownership、gestures、lifecycle，组内必须真正执行 check/equal/near 断言。harness.mouse(type,x,y) 与 input(method,params) 将请求交给 Chrome CDP，可用 Input.dispatchTouchEvent 回放多指，不应把手工构造 PointerEvent 当作真实 capture 验证。固定 tools/consumer.mjs 会直接调用新增 manager 与现有 Preact workbench，检查 Portal实际DOM、关闭记录及销毁。新增 examples/boundaries.mjs 导出 async mount(root)，返回 `{app,portalHost,destroy}`，其中 app 是 mountWorkbench 的实例，示例按钮可开嵌套菜单并显示关闭记录。运行前删旧输出，任何缺文件、空文件、空组、全skip、异常或错误退出都不能通过。生产代码、测试和示例使用JavaScript。
