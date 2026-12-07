# 图纸批注工作台

这里保留 panzoom 的完整生产入口 `index.js`、`lib/`、`index.d.ts` 和 MIT 许可证。上游是 https://github.com/anvaka/panzoom ，固定提交 a1ca7bde510a2be308b154325382a87b9e9d92e2；这些文件未经修改。application/、examples/、fixtures/ 和 tools/ 是新增的应用上下文与运行工具，不是上游源码。没有提供 affine 模式或 rotateTo 的实现。

vendor/ 包含上游 package-lock.json 固定的 amator 1.1.0、bezier-easing 2.1.0、ngraph.events 1.2.2 和 wheel 1.0.0，来自原始 npm 归档，每个目录保留原许可证。构建器从当前 index.js 和 lib 递归打包，不读取任何预制 panzoom bundle。Node.js 22+、本机 Chrome/Chromium 和回环 HTTP 即可运行，无 npm 安装步骤。Linux 环境可通过 CHROME_BIN 指定可运行的 Chrome。

## 操作和运行

`node tools/server.mjs` 构建后输出演示地址。拖动、滚轮、取景和绕批注点旋转由 application/viewport.js 委托给同一个 panzoom 实例。旋转按钮在新接口尚未实现时会显示错误，这是待开发功能。DOM 视口有 CSS 剪切与非均匀缩放；SVG 有带留白的 viewBox 和变换父 g。批注坐标来自 fixtures/drawing.json。

`node tools/run.mjs baseline` 用固定尺寸和可控帧队列调用生产 createPanZoom 及两种控制器，检查平移、缩放矩阵、取景模型和监听释放。这仅是局部控制流检查，不是 DOM、浏览器布局或真实交互证据。`node tools/run.mjs browser-baseline` 用真实浏览器检查旧有平移和锚点缩放。不要把前者的成功写成后者成功。

`node tools/run.mjs target` 删除旧 output/ 和 reports/，从当前源码构建，打开真实页面，执行 tests/affine.mjs，再用独立消费者调用 application/viewport.js 的 rotateClient、zoomClient、fit 和生产鼠标事件。每次成功都会产生新的 reports/target.json；缺文件、空文件、没有指定函数、零断言、skip、抛错、提前 process.exit 或浏览器失败都不会成为成功。运行器需要正常完成所有阶段并向父进程发送完成消息。

## 新模式的公开约定

affine 默认 false。affine:true 的两类控制器都以 `T(x,y) S(scale) R(angle)` 表示图纸自己的相似变换，x/y 是目标父节点局部坐标，scale 为正数，angle 是保存的绝对弧度。起始图纸节点自身没有 transform，父节点与视口已有变换保留。外层只支持可逆二维仿射，无 perspective；bounds、autocenter、自定义 controller、transformOrigin 不在新模式范围，smoothScroll:false。旧模式的坐标与行为不变。

rotateTo(x,y,angle) 的 x/y 与 zoomAbs、zoomTo、smoothZoom、smoothZoomAbs 一致：screen clientX/clientY 分别减去 owner.getBoundingClientRect().left/top，仍沿屏幕轴，不能当成 owner 的局部轴。rotateTo 保持 scale，使该客户区位置指向的图纸点不变。鼠标、单指平移、双指缩放及滚轮继续使用原事件入口，不增加旋转手势；每次操作重新考虑滚动、父变换和尺寸变化。父坐标里的 moveTo/moveBy 沿用原含义。

showRectangle 保持 angle，把图纸矩形四角投影到实际 owner 内容框后取最大可行正 scale（还受 maxZoom 限制），投影包围盒中心放在内容框中心。SVG 的内容框是根 svg 的完整客户区，包含 preserveAspectRatio 产生的留白，不是只取 viewBox 内容。minZoom 大于最大可行值则抛 RangeError，不改相机。输入数值、矩形正宽高和映射可逆性在变更状态之前检查；非法旋转参数抛 TypeError，不可逆映射抛 RangeError，事件遇到不可逆映射忽略。rotateTo/showRectangle 取消已有 smoothMoveTo/smoothZoom/smoothZoomAbs 的后续写入，从当前呈现的相机状态操作，安排显示帧并继续发出 transform 事件；不要求另加 rotate 事件。

## 新增检查接口

tests/affine.mjs 导出 `cases = {geometry, coordinates, fit, handoff}`，恰好这四个函数。每个函数接收 `{check, page}`，返回 undefined 或正常 resolve 的 Promise；每组至少调用两次 `check(boolean, label)`。不支持 skip 或自报通过数，check 必须由实际观测得出。异常、false、非布尔参数、少于两次检查和 case 结束后迟到的 check 都失败。

page.goto(url) 打开页面并等待 window.appReady；page.evaluate(fn, ...args) 在真实页面执行可序列化函数并等待 Promise。函数不能捕获 Node 外层变量，用参数传值；页面提供 window.views、window.drawing、window.remount(kind, affine=true)。views[kind] 包含 owner、target、parent、camera、screenPoint(id)、rotateClient(clientX,clientY,angle)、zoomClient(clientX,clientY,scale)、fit()、dispose()。

page.mouse(type,x,y,extra) 使用 Chrome Input.dispatchMouseEvent，type 可为 mousePressed/mouseMoved/mouseReleased/mouseWheel，extra 可带 button/buttons/clickCount/deltaX/deltaY。page.touch(type,points) 使用 Input.dispatchTouchEvent，type 可为 touchStart/touchMove/touchEnd/touchCancel，points 中使用 {x,y,id}；单指、双指都从真实应用监听器进入。不要用 DOM mock 替代这些交互。检查应自行重新 mount，等待显示帧再读真实节点几何，不能只读取 getTransform 或只打印预期坐标。固定消费者会另行检查矩阵实际作用在图纸上的结果。

请保留演示页的 rotate、fit、reset 按钮 id 和上述 window.views/window.remount 接口；固定消费者会用真实鼠标点击 rotate，检查页面按钮经应用包装调用生产相机后的两类图纸位置。
