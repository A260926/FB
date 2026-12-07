现有应用是文档文本/主题两个Nano Store驱动的预览面板。`app/sync-preview.mjs` 用原同步effect创建资源、放入容器，并在下次更新前清理。`server/render.mjs` 提供正常文本预览，HTTP入口在 `server/http.mjs`。新增 `/?latest` 由已经存在的 `app/latest-preview.mjs` 使用新API，并非自行实现调度器。

请在 `vendor/nanostores/effect-latest/index.js` 增加 `effectLatest(stores,callback,{onError})`，提供相应index.d.ts并从库根index.js/index.d.ts导出。stores是一个store或非空store数组；每个来源提供get()/listen()。callback收到 `(values, context)`，values始终是本次起跑时的值数组快照；context为 `{signal,onCleanup(fn),publish(fn)}`。callback可同步或异步返回void或清理函数，清理函数可返回Promise。onCleanup在callback结算前登记资源清理；结算后再登记抛错。返回清理与显式登记分别算一次注册，按注册逆序逐一await，单个错误不跳过其余清理。

创建时先挂所有来源监听，再在microtask启动首轮，以起跑时get()的完整向量为准。依赖通知立即使当前run失效并abort其独立signal；callback忽略取消也没关系，必须等待它结算，并清理所有已登记和晚返回的资源，之后才可启动下一轮。等待callback或清理期间的多次变化合并为一轮最新值，不得并行启动多个run，也不丢掉清理中写入来源触发的新值。每次通知均会失效当前run，即使随后值改回原样；同一同步栈或batch产生的通知合并，不能因多store监听读到混合向量。不得修改原同步effect或atom/batch的既有语义。

context.publish(fn)仅在所属run仍有效且控制器未停止时同步执行fn并返回true；否则不执行、返回false。旧callback晚获取的资源必须清理而不能发布。publish有效时fn抛错会原样抛回callback；若callback没有捕获，则按本轮run错误清理，不自动重试原向量，后续依赖通知仍可启动。callback拒绝/抛错通过onError(error,{phase:'run',run:正整数})报告，清理错误phase为cleanup；被abort的run报AbortError可忽略，其他错误即使在取消后也报告一次。onError是调用方提供的同步且不抛错函数，缺省为console.error。异常不造成未处理Promise拒绝，也不阻断后续最新run；所有控制器互相独立。

返回控制器只有stop()：同步退订全部来源、失效并abort当前run，之后不再起跑或publish；返回同一个Promise，等在途callback及所有清理结算、错误报告完成后resolve。首次microtask前stop不得执行callback。清理中可同步调用stop或修改store，不能把已停止控制器唤醒；清理函数不可等待自己所属控制器的stop Promise。原控制器清理期间重挂一个新面板时，旧控制器不得控制新控制器的signal、订阅或发布。已有资源的dispose只清它自己的节点，不能清空新面板容器。

运行 `node tools/run.mjs baseline` 可核对真实库的同步effect、batch、onMount和HTTP预览；其中DOM记录器只说明局部控制流。完成后 `node tools/run.mjs target` 经生产预览消费者执行固定的迟到资源、等待清理、最新值、stop和错误场景，再跑新增 `tests/latest-effect.test.mjs`（至少四个有效Node测试，无skip/todo），最后执行新增 `examples/preview.mjs` 的runExample()。例程实际调用新API，返回 `{views:[发布文本...],released:完成清理的资源数}`，至少有两次不同输入的已发布视图并清理至少两个资源；运行器先删旧输出，再写新的 `.output/example.json`。可用tests/record-root.mjs做局部资源记录，不把它当真实DOM。

正常页面运行 `node server/http.mjs` 后打开 http://127.0.0.1:8080/?latest，修改文本/主题并卸载重挂。`node tools/run.mjs browser` 用系统Chrome真实回放HTTP、Blob链接与DOM节点归属；`browser-baseline`回放原同步页面。Node >=24，无需npm依赖；Chrome可由CHROME_BIN指定。实现、测试、例程都使用JavaScript/TypeScript，不使用Python。

新增测试公开接口：tests/latest-effect.test.mjs 导出 async runTests({test})，在函数返回前用 test(name, async check=>{...}) 注册至少四个不同名称的测试；每个测试必须调用运行器提供的 check(condition,message)、check.equal(actual,expected,message)、check.deepEqual(...) 或 await check.rejects(...) 至少一次。运行器逐项等待并计数实际断言，空回调和错误都会失败，不使用 skip/todo。测试内正常导入生产模块，不能改固定运行器。

例程导出 async runExample({openPreview})；openPreview(text,theme) 由运行器提供，内部经 app/latest-preview.mjs 调用新增 API，返回 setText(value)、setTheme(value)、await waitView()、await waitChange(previousView) 和 await stop()。用 waitView 取得首个实际文本，修改输入后用 waitChange 等待下次文本，最后等待 stop；返回 {views:[实际取得文本...],released:实际完成释放数量}。固定运行器会为资源附加当次唯一标识并记录真实发布与释放，返回值必须与观察序列一致；至少两个资源、两次不同视图，所有会话均须停止、所有取得资源均须释放。只使用公开能力，不修改 tools/exercise.mjs 或其他固定消费者来满足检查。
