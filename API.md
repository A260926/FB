这是规则试算表单：普通入口 app.NewEngine/Evaluate 经 Expr 编译与 VM 执行业务规则，HTTP POST /api/full 接收 source、schema、values，返回 {value}。web/form.mjs 提交同一协议；threshold 留空时，部分试算发往 /api/partial。Node 只负责固定运行入口，Go 与浏览器 JS 都不需要下载依赖。

新增根包 partial.go，提供以下公开接口，可分拆其他实现文件：

`func CompilePartial(input string, options ...Option) (*PartialProgram, error)`
`func RunPartial(program *PartialProgram, env map[string]any, unknown []string) (PartialResult, error)`

PartialResult 包含 Known bool、Value any、Missing []string、Residual string。CompilePartial 接受 Env(map[string]any) 描述完整字段类型及 Optimize(bool)，先做与现有 Expr 一致的语法和类型检查；不读取未来请求值，也不执行业务函数。不支持的配置或语法返回错误，普通 Compile/Run 不变。app/partial_consumer.go 已按这些签名直接消费新 API；它带 partial_target build tag，不能用改成旧 API 或常量结果替代新实现。默认页面可用普通试算；新模式以 go run -tags partial_target ./cmd/server 启动。

第一版范围是应用表单的纯表达式：nil/bool/int/float/string 字面量、数组和字符串键 map 字面量；根标识符、字段/下标读取；一元 +、-、!；二元 +、-、*、/、==、!=、<、<=、>、>=、&&、||；三元 ?: 和现有 let；len、sum、map、filter、all、any。map/filter/all/any 支持嵌套谓词、#、#index 与合法外层 let。依照现有 checker，let 不允许重声明外层或环境的同名字段。正则、范围运算、可选链、方法、宿主函数、其他 builtin、ConstExpr、自定义 AST visitor 和用户运算符均明确拒绝，不能静默回退完整求值；注册 Function 的回调不得在拒绝前执行。算术、比较、集合和类型转换复用现有 Expr 的执行语义，不能另外实现一套运算器。

schema 和 env 的数据限定为 nil、bool、string、int、有限 float64，以及递归的 []any、map[string]any；拒绝函数、指针、结构体、循环容器和非有限数值。若运算结果无法表示为这些有限字面量，部分入口返回明确错误，原 Run 的行为不改。schema 的值仅供声明类型，不拿来填充未知或缺失的请求值。unknown 是区分大小写的根字段名集合，必须在 schema 中声明；重复项合并。标为未知的字段可不出现在 env，若出现也忽略其值；其余 schema 字段必须在 env 中提供。显式未知不是已知 nil、false 或零。非法 unknown 或不支持的数据在运行前返回错误，不把它们默认为零值。

Known=true 表示结果已经确定：Value 是独立持有的结果，Missing 为空，Residual 为空。否则 Value=nil，Residual 是可读且可再次用普通 Expr Compile/Run 计算的源表达式，Missing 为残余中的未知自由根名，去重并按字典序排列。只需给这几个未知字段填值，不需再交本次任何已知字段；对与声明类型相容的填值，残余结果必须与原规则在完整输入下的结果相同。返回值、Missing、Residual 和已捕获容器都不得借用可变的请求容器或本次工作区。两个请求可交替或并发使用一个 PartialProgram，不能互串值、修改编译计划或覆盖前次结果。相同计划、值和未知集合产生相同的 Residual，map 遍历及 unknown 顺序不能影响输出。

已经实际走到且不依赖未知的子树须执行并冻结为对应字面量；已知条件删去未选分支。比如 subtotal=100、eligible=true、threshold 未知时，let adjusted = subtotal * 0.9; eligible ? adjusted >= threshold : false 的残余应把乘法冻结成90，并去掉 eligible 的分支，只剩 threshold 未定；不是把整个源文本加原 env 存下来。len(rows)+limit 在 rows 已知而 limit 未知时，也要先得到具体长度，不能只把 rows 换成数组以后留下 len 调用。无须化简 unknown+0 或根据两个未知子树做代数推理。

保留从左到右的惰性控制：已知 false 的 &&、已知 true 的 || 不访问右侧；已知三元条件只访问选中支。控制条件未知时，保留未确定的分支并捕获其中的已知输入，不能为了折叠而执行那些分支的下标读取或 builtin。允许保守地把 unknown && false 继续留为未知，不要求推理为 false；同样不要求提前展开含未知谓词的 map/filter/all/any。all/any 的未知谓词不得绕过可能的短路去执行后续会出错的迭代。strict 运算遇到未知时可以保留其余工作，已确定执行的错误返回 error；不得猜结果。已知 nil 仍按普通 Expr 计算。flag ? rows[9] : 7 在 rows=[1]、flag 未知时必须成功返回残余，填 flag=false 得7、填true仍是普通下标错误；flag 已知false直接返回7，已知true则返回错误。保留数组/字符串/浮点的字面量类别、括号与合法作用域，字符串内容中的字段名不作替换，嵌套 # 仍属于各自谓词。

未来检查入口 node tools/run.mjs target，公开固定消费者 contract/fixed_test.go 同时经 app.PartialEngine 与 HTTP 入口测试上述行为；固定文件不能改成绕过新 API。新增 regression/partial_test.go，package regression_test，四个顶层 Go 测试名为 TestPartialBranches、TestPartialBindings、TestPartialIsolation、TestPartialErrors。每项调用 taskcheck.Run(t, func(c *taskcheck.Checks){...})，通过 c.Check(bool,message) 或 c.Equal(actual,expected) 执行内容断言；运行器检查 Go JSON 的 run/pass，逐项要求 TASK_ASSERT 正数，任何空测试、零断言、skip、缺文件或错误退出都失败。TestPartialBindings 包含 let 和嵌套谓词，TestPartialIsolation 包含容器冻结、前次结果及并发共享计划；其余覆盖短路/延迟错误和非法配置/输入。

新增 examples/partial/example.go，package partialexample，导出 Run(d *taskdemo.Driver) error。例程调用 d.Partial() 取得实际残余，再将该字符串分别交给 d.Complete(residual,true) 和 d.Complete(residual,false)，处理错误并展示两次结果。Driver 是固定生产能力：每次随机生成已知 label，规则 flag ? label : "off"，Partial 经 app.PartialEngine 真调用新 API，Complete 只用 flag 经普通 Expr 编译并运行实际残余；固定主程序观察所有调用及结果。空函数、只输出常量都不能满足观察计数。运行器先删除 .output，再调用例程并写新的 .output/example.json，不使用旧输出。

正常基线 node tools/run.mjs baseline 调用已有真实 Expr、原 HTTP 服务和页面静态入口，不能以编译成功代替行为断言。Node >=24、Go >=1.21，构建禁网且 GOENV=off，不需要 npm 或 Go 模块下载。页面 node tools/run.mjs serve 等价于新模式服务入口，打开 http://127.0.0.1:8080/；默认 go run ./cmd/server 则保留完整试算且部分入口返回501。浏览器页面可手动使用；作者未实测浏览器交互，不声称已验证布局或点击。实现和新增测试/例程只用 Go，Web 表单用原生 JavaScript。
