# 滚动接力接口

待新增 `MobileDragDrop.createScrollChainOverride({threshold, velocity})`。两项均为正有限数，单位 CSS px；省略时分别为 60、16。返回可传给 polyfill 配置的 hook，签名与原 `scrollBehaviourDragImageTranslateOverride` 相同。结束手势时生产 controller 会以四个 undefined/空回调参数通知 hook；此时释放任务，下一笔从新输入开始。

每帧每轴至多一个 velocity 预算，不按祖先数量放大。以该轴第一层 overflow auto/scroll 的元素的 client 框决定激活，边框不计。触点在框外不激活，距边严格小于 threshold 才激活；两带重叠取更近边，等距不激活。元素没有剩余容量也必须保留在链中以决定起始意图与屏障。隐藏溢出的祖先不主动滚动。滚动链沿真实DOM祖先到 document.scrollingElement，文档根只访问一次；标准模式body不作为第二个根重复消费。空余量不再向外传，每层只传实际 scroll 差之后的余量。contain/none 只阻断声明的轴，不阻止该容器自身消费。预算被屏障截掉后不在别处补回。

例如 y 向下预算16，inner离底还3，outer还足够：inner +3，outer +13，页面 +0。下一帧从新的实际命中重新找链。若inner的overscroll-behavior-y为contain：inner +3，outer +0；若同帧x无屏障且inner的x容量只剩5，则x余11仍可给outer。外层是否贴近自己的边缘，不重新决定继承余量的方向和速度。

每帧使用保存的最新client触点和真实elementFromPoint（拖影不参与命中），重新量client框并读overflow/overscroll行为；祖先滚动、移走、重新挂载或更换屏障后使用新链。无触摸事件的新帧也能更新生产controller的命中目标。通过已有拖放处理周期派发dragenter/over/drop即可，不要求每帧强制事件。页面滚动只影响拖影page坐标；client命中坐标始终是原触点。停止手势不留滚动RAF；单容器默认路径保持可用。

# 新增文件约定

`tests/scroll-chain.browser.mjs` 默认导出 async `({rig,check})`。调用 `await check.group(name, async()=>{...})`，三个name分别为 `budget`、`barriers`、`lifetime`，每组至少两次check(condition,label)，失败抛错；不得skip。budget覆盖双轴余量，barriers覆盖动态屏障和变更后的祖先，lifetime覆盖静止触点的页面命中及下一手势。

`examples/scroll-chain.mjs` 导出 `mount(root)` 和 async `run({rig,check})`。mount在root里呈现可操作的滚动接力页面，可复用mountBoard后setMode('chain')；run至少两条行为断言，并返回 `{scroll: {inner,outer,page}, dropTarget: "实际目标"}`，从实际事件和滚动位置采集。

rig.board包括root、inner、outer、items、events、setMode。rig.reset(mode='single')结束旧触摸、清帧并复位滚动；rig.start({x,y})从真实可见的固定卡片托盘发起触摸并移动到给定client点；rig.move({x,y})追加触摸移动；rig.tick(n=1)先执行n轮RAF再执行拖放处理周期；rig.iterate()只执行一次拖放周期；rig.end()松手并执行结束周期；rig.point(dx=10,dy=10)返回inner client右下角向内偏移后的点；rig.snapshot()给出inner/outer/page的x/y、事件和剩余任务数。整个rig使用真实Chrome布局、滚动、elementFromPoint和TouchEvent，只有RAF/interval调度可控，不模拟DOM。
