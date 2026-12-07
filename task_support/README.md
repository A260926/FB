# 本地运行
Node.js 22+ 和系统 Chrome/Chromium；CHROME 可覆盖浏览器路径。无 npm 安装。

node task_support/baseline.cjs 用最小宿主调用当前生产日期状态和HTML字符串生成，不证明浏览器交互；node task_support/browser.mjs baseline 是额外真实浏览器现状回放。node task_support/browser.mjs target 运行固定消费者、新增回归和示例。

新增 locale-channel.js 以浏览器脚本发布 Pikaday.LocaleChannel；tests/locale-switch.test.js 发布 LocaleSwitchTests 对象，draft/composition/lifecycle 三个异步或同步函数各接收 {check,equal,Profiles,Booking,emit,day} 并调用真实生产组件。每组须有实际断言，不能 skip。错误应抛出。
examples/locale-switch.html 应有两只日历、语言切换按钮和可编辑文本，脚本自动切换语言并用真实频道核对一次所选日期不变、另一字段格式变化后，将 LOCALE_DEMO_OK 写入 output#demo-result。可见页面保留继续手动操作。

API：new Pikaday.LocaleChannel(profile)、channel.get()、channel.set(profile)；new Pikaday({localeChannel:channel,...})。profile 为 app/profiles.js 的结构，频道复制 i18n 的数组；get 返回快照，调用者修改不能影响频道。set 同步发布，重复 id/profile 也可更新，销毁实例不得再响应。非法 profile（缺 id/parse/toString、月份非12项、星期非7项、firstDay非0..6整数）须在改变频道前抛错。

首个 input（或更早的 compositionstart）固定编辑语言；后续切换只更新日历，脏字段值/selection 保留。change 在非组合状态提交；compositionend 自身不提交，随后 change 按已固定语言解析。无效/禁选草稿保留并标 aria-invalid，Date/回调不变；成功清除标志、按当前频道格式化并只走一次现有 onSelect。重复相同 Date 不重发 onSelect。Escape 恢复最近有效 Date 的当前语言文本并结束编辑。setDate/clear 和日历选择终止旧草稿，后续输入重新绑定当时语言；空文本 change 等同 clear，沿用 clear 的通知规则。未订阅实例保持原行为。

语言发布不改变日历开闭、显示月份、选择日期，不触发 change/onSelect；不得由 draw 的延迟 focus 抢走焦点。当前字段有脏输入/组合输入时方向键保持原生编辑行为。实例销毁解除字段事件和频道订阅。浏览器合成 composition 事件只证明可重放的事件顺序，物理输入法行为仍需人工验证。

固定 target 页面保留一只内联日历，另一只通过 Booking.mount 的 bound:true 选项打开弹层。先等待构造和 show 的回调，再将焦点交给另一输入框或 outside 按钮，发布新语言并等待 80ms；活动元素用 document.activeElement === 原元素核对，输入选区同时核对 selectionStart、selectionEnd 和 selectionDirection。equal 只比较可序列化值，不能用来证明 DOM 身份。语言发布当下不关闭弹层；之后因失焦触发的原有关闭计时器仍按原行为运行。
