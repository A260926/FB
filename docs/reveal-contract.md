# 详情整体显露接口

新增 `createRevealController({inspector, containers, viewportInsets={top:8,bottom:8}})`。inspector 是 createInspector 的返回值；containers 是从内向外、包含 anchor 的全部滚动祖先数组，每项 `{element,insetTop,insetBottom}`，留白为非负 CSS 像素。公开 `reveal(): Promise<{status:'revealed'|'blocked'|'cancelled'}>`、`cancel()`、`dispose()`。reveal 需要 inspector 已打开；关闭状态或 dispose 后调用返回 cancelled，重复 cancel/dispose 无副作用。reveal 的新请求取代旧请求。普通 inspector.open 的行为保留。

支持同一 document 的纵向普通块布局：一到多层 overflow:auto/scroll 容器，无 transform、缩放、sticky、fixed 祖先，容器互为严格祖先，anchor 在最内层。页面本身不滚动；不要求横向显露，水平方向仍使用现有 shift 定位。浏览器原生 scroll anchoring 和平滑滚动已由样式关闭。不要改变容器尺寸、内容、锚点位置、面板尺寸或原有定位间隔以满足可见性。

每层安全带为其 client 区域上缘加 insetTop 到下缘减 insetBottom，须计 clientTop，不能把 border 算成可见内容。视口安全带为 [viewportInsets.top, innerHeight - viewportInsets.bottom]。需要完整容纳的竖直区间是条目 border box 的上缘到条目下缘加 8px 加面板实际 border box 高度；面板始终 bottom-start，不允许翻到上方。panel 是 body 下 fixed 元素，但产品要求其同样落在每层安全带内。只改变 containers 的 scrollTop，在 [0, scrollHeight-clientHeight] 内取值。若有多个解，按 containers 逆序依次比较每层相对调用时 scrollTop 的绝对移动距离，再比较该层最终 scrollTop；前一层未分出差异才比较下一层。可见时即零移动。以 1 CSS px 容差比较实际布局。

reveal 在调用时测量并计划，在下一次 requestAnimationFrame 才写滚动；整笔不可行返回 blocked，不得试滚探路。不修改传入数组。提交前如果任一容器 scrollTop、client 区域、scrollHeight、祖先关系、anchor 矩形、panel 尺寸或连接状态、inspector.opened 与测量时不同，则 cancelled，不重新争夺用户位置。调用 cancel/dispose、新 reveal 或关闭面板同样取消等待中的请求。提交自己的滚动后调用 inspector.position，等待定位完成再返回 revealed；之后不持续跟随或自动重新显露。提交后发生的普通用户操作不要求撤回已完成的滚动。

新增测试默认导出 async function，内部经 tools/harness.mjs 的 scenario(name,fn) 注册 planning、atomicity、lifecycle 三组，每组必须执行 check/equal/near 断言。禁止全 skip 或空函数。固定消费者 tools/consumer.mjs 直接创建真实 inspector 和新 controller，并检查滚动结果与定位。示例 examples/reveal.mjs 导出 async mount(root)，返回 `{scene,inspector,controller,destroy}`；scene 采用 app/scene.mjs 的 mountScene。示例能通过按钮实际调用 reveal，呈现三种状态，destroy 释放 controller、inspector 和场景。所有新增实现、测试、示例用 JavaScript。
