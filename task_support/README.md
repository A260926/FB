# 运行与源码

使用Node.js22+，无需npm安装。`node task_support/node-baseline.mjs`只在固定Happy DOM20.8.4执行现有生产复制/删除/历史，不能证明真实selection、IME或布局。完整测试DOM及其依赖位于tests/runtime，生产页面不加载它。`node task_support/run.mjs baseline`在真实Chrome执行基础行为；可用CHROME_BIN指定浏览器。`node task_support/run.mjs serve`提供可看页面。vendor/trix/trix.js为Trix2.1.15官方npm的未修改UMD，发布gitHead与固定提交相同，内含未修改DOMPurify3.2.5；原始Trix源码供阅读，任务的新功能在app目录，无需重建Trix。

# API约定

新增 `app/async-cut.mjs` 导出 `createAsyncCut({element,write})`。element为已连接、已初始化的真实trix-editor，write是同步调用且可返回Promise的函数。构造时非法输入同步抛TypeError，不能改变编辑器。一个元素只允许一个活动控制器，重复绑定同步抛Error；dispose后可重新绑定。控制器提供cut()、state()、dispose()，state为idle、writing、disposed。

cut始终返回Promise。在用户触发的同一调用栈内取得当时非空选区的独立快照，立刻调用write(payload)，不能先await导致丢失用户激活。payload只有text/plain和text/html字符串；沿用Trix真实选区的toSerializableDocument/DocumentView语义，plain去掉Trix补上的一个末尾LF，HTML保留原选区格式，不包含未选正文，不发自有JSON类型。字符串不可与之后正文/选区变化共享状态。write失败或同步throw原样拒绝cut，不recordUndoEntry、不更改正文、选区或redo。

空选区返回{status:'empty'}，当前正在composition返回{status:'blocked'}，均不调用write。writing期间再次cut返回{status:'busy'}，不排队也不启动另一次系统写入；包括已失去删除资格但write尚未结算的情况。状态在调用write前进入writing，所以write回调重入同样busy。正常写成功且仍有效，返回{status:'cut',range:[a,b]}；a,b为触发时Trix逻辑半开位置。写成功但失去删除资格，返回{status:'copied',reason:'edited'|'composition'|'detached'|'disposed'}，不再改正文或历史。disposed优先，其次detached，随后composition，最后edited。调用disposed控制器cut以name=DisposedError的Error拒绝，不再write。dispose幂等，释放监听/归属，但不宣称能撤销已经发出的系统写；旧Promise仍等待write并以copied/disposed结束，旧write拒绝仍原样拒绝，不改新控制器。

删除资格：触发后任意实际正文或附件属性变化、undo/redo造成的正文变化都使其永久失效，编辑再undo回完全相同字符串仍失效；loadHTML/loadJSON/loadDocument/loadSnapshot即使相同正文也开始新历史并失效。compositionstart使正在等待的剪切永久失效，即使compositionend没产生文字。单纯改变选择、焦点、滚动或外部控件不失效。完成时element已断开连接按detached处理；不要求在断开后重新连接的历史中恢复资格。这个功能不变换编辑后的旧锚点，也不在后续编辑中继续追踪原范围。

成功时删除的是原范围，不是那时的当前选区。正文未经改变，因此当前模型选区每端x按删除[a,b)映射：x<a保留，a<=x<=b变a，x>b减b-a。若仍在该编辑器，保留映射后的当前选区；若焦点/DOM Selection已在其他控件，不能把它抢回。一次删除占独立undo步骤，不与相邻输入合并；undo还原正文和提交删除前的当前模型选区，redo还原删除结果和映射选区。写入失败/失效不能清redo；不要先删再靠undo模拟外部写失败。继续使用Trix原正文/Composition/UndoManager，不把编辑器替换成另一套DOM或字符串副本。原同步原生cut/copy/paste行为保持。

`mountDesk(root,{html,write})`接通控制器，返回desk.cutter、desk.cut()和原有editor/element/dispose；write缺省时使用navigator.clipboard.write同时提交两种Blob。新增按钮data-cut、状态output；dispose同步释放cutter再清页面。按钮点击和desk.cut共用一个控制器。固定消费者分别从desk生产入口与公开createAsyncCut调用，校验外部写、当前选区映射、失败redo、ABA和焦点保护。

# 新测试与例程

`tests/async-cut.test.mjs`导出async TestPayload(check)、TestEligibility(check)、TestHistorySelection(check)。各组必须实际断言。check(actual,expected,message)深比较JSON值；可比较布尔对象身份。覆盖跨格式/块、失败与同步throw、busy/重入、编辑ABA/同文reload、composition、dispose/重绑、删除原范围、选区两端映射、焦点移出及单步undo/redo。真实浏览器执行，不使用手写DOM替代。

`examples/async-cut.mjs`导出async `mountExample(root,{mountDesk,html})`和`runExample({check,mounted,root,scenario,checkpoint})`。mountExample在root内使用传入的真实mountDesk创建且只创建一个desk，传入html与可控的write，返回对象含同一个desk。页面有真实编辑器、待定写入列表与三个button，分别带`data-example-action="cut"`、`"approve"`、`"reject"`。cut按钮实际调用返回的desk.cut()，批准/拒绝按钮结算write返回的Promise；拒绝使用`Error('ExampleDenied')`。还应能手动移动选择、继续编辑、undo/redo，显示实际结果。`node task_support/run.mjs serve`后打开`/task_support/example.html`可操作此例程，该页面同样传入真实mountDesk，生产页面不使用测试DOM。

固定观察器为每次运行生成不同正文，经真实mountDesk装入，并包装其write与cut以记录真实调用、Promise结算与payload；例程不能另建编辑器代替这个desk。观察器按cut、copied、rejected三种scenario依次调用runExample，每次之前重载原文并选中scenario.range。runExample先`await checkpoint('start')`，此步骤由固定观察器点击cut按钮并立即核对调用及原文。随后cut及rejected场景将当前模型选择移动到scenario.waitingRange；copied场景将光标移到0并用editor.insertString插入scenario.editPrefix。再`await checkpoint('pending')`核对等待阶段，最后`await checkpoint('settled')`让固定观察器点击批准按钮（rejected点拒绝）、等待原始生产Promise并核对结果。三个checkpoint均须await，顺序固定；不要在runExample中额外点击这三个按钮或直接调用cut/结算write。观察器不修改正文或选择；它在等待时暂停runExample，只有真实按钮处理器可以完成该次批准或拒绝。runExample应使用check做实际断言，返回值不作为运行证据。

观察器独立检查按钮点击顺序、真实cut/write各一次、批准前Promise与cutter均在等待、独立payload匹配随机选区、原文未预删；批准后从原始生产Promise与真实编辑器读取结果、正文和映射后的选择。编辑场景必须只复制，拒绝场景必须传播同一个写入错误且不删除。out/async-cut.json由这些观测生成，包含三个runs；不采信例程自报的plain、正文、status或常量对象。接口与输入都在这里公开，不要求例程猜测随机正文。

`node task_support/run.mjs target`依次运行新三组、独立消费者及新示例；缺文件、空文件、缺导出、零断言、异常、浏览器提前退出/无报告都失败。开始清out，成功后才生成out/async-cut.json。task_support与tests/runtime是固定支架；新增实现放app目录。
