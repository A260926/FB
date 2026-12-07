# 带签名草稿编辑接口

新增 `github.com/emersion/go-message/draft`，由邮件客户端调用，产品不需要命令行界面。源树包含完整的 message、mail、textproto、可选 charset 适配器和固定 vendor；请复用已有头字段、MIME 和编码能力。当前流式 API 已能原样透传未消费的 multipart body，但不能在遍历后继续编辑和反复保存。

## API

```go
func Read(r io.Reader) (*Document, error)
func (d *Document) SetHeader(path []int, name, value string) error
func (d *Document) SetText(path []int, text string) error
func (d *Document) Invalidated() [][]int
func (d *Document) WriteTo(w io.Writer) (int64, error)
```

路径取读入树的零起点 multipart 下标，根是 nil 或空切片。Read 完成后持有自己的输入，调用方可丢弃 reader 和参数切片；一个文档串行使用，不要求并发修改。失效签名的序列化转换不改变后续编辑所用路径。Invalidated 返回所有已失效 signed 容器的原路径，按整数路径字典序排序（祖先在后代之前），每层切片均为独立副本；没有失效时 nil/空切片均可。操作参数不能被后续外部修改影响。

SetHeader 按字段名大小写无关替换全部同名项，未涉及的字段保留原始字节；name 是非空可打印 ASCII 字段名（不能有冒号或空格），value 不得有 CR/LF。禁止直接改 Content-Type、Content-Transfer-Encoding、MIME-Version，避免结构和编码与树不一致；允许 Content-Disposition 等其他字段。SetText 仅支持 text/* 非 multipart 叶子，text 必须是有效 UTF-8；它替换全部解码后文本，保留子类型，charset 改为 utf-8，传输编码改为 quoted-printable。其余头保留；对未知输入 charset 的整段替换也可以，因为无需解码旧正文。两种操作均作为替换计入改动，不要求检测语义相同。坏路径、负下标、结构头、非法值、非文本目标及签名数据子树上的直接操作报错，并保持写出结果和 Invalidated 原样。

## 读写范围

支持 CRLF 的完整 MIME 消息，multipart 容器支持任意子类型，叶子保持不透明，message/rfc822 不向里面继续递归；不支持修改其中的嵌套邮件。正文已有未知编码和 charset 时未动叶子仍须原样保留。Read 需要实际消费输入并识别 I/O 错误；头损坏、multipart 无 boundary、缺闭合分隔或 signed 结构损坏返回 nil 文档及错误。每个 multipart/signed 必须正好两部分，protocol 不为空且大小写无关地对应第二部分的媒体类型，两个子部件都必须有完整头块。不要猜测或修复损坏签名树。这里只需支持最大 16 MiB 的邮件和深度 64 的 multipart；超出明确报错。无需兼容裸 LF、transport-padding 分隔行或部分读取结果。

原样写出意味着包括顶层头、重复字段、头折叠、编码正文、所有分隔行、preamble 和 epilogue 的完整输入一致。编辑只重建必要的实体和容器；未动子实体字节原封不动。WriteTo 可重复调用，不修改文档；返回实际成功写出的字节数，遇到 writer 错误或短写立即返回错误，随后换新 writer 仍能输出完整内容。

## 签名覆盖

multipart/signed 的第一部分（完整 MIME 头、空行、编码 body）是被签内容。自身容器头不在自己的签名内，却可能在外层 signed 的第一部分内。覆盖区编辑把覆盖祖先标为失效；不会影响另一个分支的签名。对第二部分及其后代的编辑一律拒绝，包括已经失效的容器。库不验证签名，保留的含义是逐字节保持输入覆盖数据及签名，不是承诺发送者可信。

失效容器写成 multipart/mixed，Content-Type 参数只留原 boundary；去掉其第二部分，保留第一部分和原 preamble/epilogue。不提升子节点、不合并父子头，也不保留 protocol/micalg。若外层签名因 inner 容器头改变而失效，inner 自己的签名仍保留；若 inner 受保护正文改变，inner 和 outer 同时失效。写出后重新 Read，转换后的 mixed 只有一个子部件，这是新文档自己的路径，与原文档稳定路径不混用。

fixture 路径：根 mixed；[0] outer signed；[0,0] protected mixed；[0,0,0] plain；[0,0,1] inner signed；[0,0,1,0] html；[0,0,2] 附件；[1] 外部备注；[2] 独立 signed。例如先改 [0,0,1] 的 X-Review，Invalidated 只有 [0]；再用原路径改 [0,0,1,0]，变成 [0] 和 [0,0,1]；后续修改 [1] 不增加失效。

## 新测试、示例与运行

新增 draft/edit_test.go，在 package draft 或 draft_test 中定义 TestDraftPreservation、TestDraftCoverage、TestDraftFailures；每个顶层组用 `taskcheck.Run(t, func(c *taskcheck.C) { ...; c.Check(actual == expected, "说明") })`。taskcheck 包位于 `github.com/emersion/go-message/task_support/taskcheck`。Check 接收 bool、格式字符串及参数，每次必须比较实际行为；组正常返回且执行至少一个内容断言才产生完成记录。空文件、零测试、空回调、全 skip、崩溃、提前退出和非零退出均失败。固定消费者独立调用生产 API，不能由新增测试自报通过代替。

新增 examples/draftedit/main.go，用法 `go run ./examples/draftedit fixtures/draft.eml reports/example`。它读取一次输入并独立构造两个文档：第一个 SetHeader(nil,"Subject","Reviewed draft") 写 subject.eml；第二个 SetText([]int{0,0,1,0},"<p>updated inner</p>") 写 inner.eml。创建输出目录并检查所有错误。两个文件都必须来自实际 draft API。生产消费者也会直接使用同一 API，检查连续修改、失效范围和多次写出。

执行 `bash task_support/run.sh baseline` 查看原有能力；执行 `bash task_support/target.sh` 跑新增组、全部 Go 测试、固定消费者和例程。脚本在执行前删除 reports 和生成的临时消费者。签名验证通过系统 openssl cms，对 fixture 的公开证书使用 -nointern -noverify；这绕过证书信任校验，内容签名仍实际验证。初始输入不包含私钥，运行不需要签名，不联网、不访问邮箱或系统证书库。Go 显式 GOENV=off、GOFLAGS=-mod=vendor、GOPROXY=off、GOSUMDB=off。
