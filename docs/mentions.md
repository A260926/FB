# 行内人员候选

API在mountComposer(host,{html,suggest})上扩展，沿用app.content/app.preview/app.dispose，增加app.popup与app.choose(id):boolean。suggest(query,{signal})返回Promise<Array<{id:string,label:string}>>；每次有效新上下文使用新AbortController。未知id、未就绪、上下文已经失效或重复确认返回false且不改正文。候选顺序保持服务返回顺序，id唯一，label始终作为字面文本。app.popup为role=listbox，option为role=option且有data-id、aria-selected；content的aria-expanded与弹层状态一致并通过aria-controls/aria-activedescendant关联。

识别范围是已聚焦content里的collapsed Selection。从光标往前，在同一DIV/P/LI文字块的同一可编辑行内区间查找@query。块起点或空白后面的@才能触发，邮箱里的@不触发。query可为空，非空字符只能为Unicode字母/数字、_、-；光标若还在这些字符组成的词中间则不触发。可跨B/I/STRONG/EM/U/SPAN普通格式文本，不能跨BR、A、CODE、嵌套块或contenteditable=false。只有尾部这一段查询交给suggest。DOM位置使用UTF-16偏移，label不当成HTML。selectionchange、input、focus/blur应刷新上下文；不要求监听没有事件的任意外部修改，但响应或确认前必须重新验证原节点、原范围和光标所有权。正文被用相同HTML重新渲染时，旧位置也失效。

compositionstart关闭弹层、中止请求并冻结候选行为；临时input不发查询、不替换DOM。组合期间，包括event.isComposing或keyCode=229的键盘事件，Enter/方向键/Escape都交给输入法，不preventDefault，不确认候选。compositionend后等待同一任务中的最终input，再从实际DOM和Selection识别一次；支持最终input位于end前或后的两种序列。不能把event.data再插一遍，也不能看到end.data为空就删除文字。开始新会话、失焦或dispose会作废待结算扫描。取消后DOM恢复就按恢复后的真实光标上下文识别；不做外部patch队列或IME撤销系统。

每个上下文由编辑根、文字块、原始token两端、token文本和当前光标共同确定。相同query在另一段或另一节点不是原上下文；无变化的重复事件不重复查询。上下文变化立即中止旧signal并关闭旧结果，即使服务忽略abort并迟到resolve也不能回显/确认；reject不得成为未处理拒绝或改写正文，可在弹层状态区显示错误。多实例不能串用状态。

候选就绪时上下方向循环切换活动项，Enter确认，Escape关闭并中止当前上下文；只要上下文不变，后续selectionchange不能立即重开。鼠标/触摸通过pointerdown选项确认，阻止默认失焦。确认前再次验证所有权，精确替换@到光标的DOM范围为一个span.mention，contenteditable=false、data-mention-id=id、textContent='@'+label；紧跟一个新建的ASCII空格，并把光标放到该空格之后。空格式包装可清理，范围外的非空节点对象、文字与监听器必须保留，不可重写整个innerHTML。更新preview，关闭弹层且同一候选不能确认两次；提及本身形成不可穿透的下一轮识别边界。
