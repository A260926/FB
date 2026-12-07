需要 Node.js 22 或更新版本，无安装步骤。所有 JavaScript 生产模块及五个小依赖均随目录提供。

运行 `node task_support/run.cjs baseline` 检查现有布局；`node task_support/run.cjs target` 加载新增的 `test/live-resize.cjs`。该文件用 `module.exports = async ({check,group,env}) => { ... }` 导出函数，分别调用并等待 `group(name, async () => { ... })`，组名为 normal、drag、inertia、wrap、rtl、grouping。每组应执行至少两个有效断言。check 提供 ok/equal/notEqual/deepEqual/throws/match/near(a,b,epsilon)。

env 提供从 js/ 加载的 Flickity、document、window、box(element,width,height)、event(type,props)、frame(timestamp)、frames。DOM 来自随附的 undom，补充了可控尺寸、选择器和手动 requestAnimationFrame；它不计算 CSS 布局，不模拟浏览器绘制。通过 box 设置测量输入；控件和输入处理仍运行真实生产代码。可以扩展该测试宿主来模拟新接口，业务行为应放在生产模块。浏览器示例用于检查实际浏览器的布局和指针表现。
