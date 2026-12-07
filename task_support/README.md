需要 Node.js 22 或更新版本，无安装步骤。Leaflet 的完整 src/ 和固定 undom 源码随目录提供，没有瓦片服务请求。

`node task_support/run.cjs baseline` 检查当前单 Marker 的真实生产路径。目标 `test/world-copies.mjs` 默认导出 `async ({check,group,env}) => { ... }`，通过 `node task_support/run.cjs target` 运行；分别调用并等待 normal、viewport、events、drag、lifecycle 五个 group。每组至少执行两个有效断言。check 提供 ok/equal/notEqual/deepEqual/throws/match/near(a,b,epsilon)。

env 提供从 src/Leaflet.js 直接导入的 LeafletMap、Marker、DivIcon、DomUtil、EPSG3857、SimpleCRS，以及 document、window、box(element,width,height)、event(type,props)、frame(timestamp)、frames。DOM 来自 undom，加了可控尺寸、选择器和手动帧队列；它不计算 CSS 布局或绘制。坐标投影、Layer 生命周期、DOM 交互注册和 MarkerDrag 都运行真实生产代码。可扩展测试宿主来支持需要的浏览器 API，业务改动应落在 Leaflet 生产源码。浏览器示例还需检查真实 PointerEvent、布局与 popup 表现。
