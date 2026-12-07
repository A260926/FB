# SSH agent 使用前确认

新增 `NewKeyringWithOptions(KeyringOptions) ExtendedAgent`。`KeyringOptions` 含 `Confirm func(ConfirmationRequest) error` 与 `Now func() time.Time`；Now 为 nil 时使用 time.Now。`ConfirmationRequest` 含 `PublicKey []byte`（SSH 公钥 wire bytes）、`Comment string`、`Data []byte`、`Flags SignatureFlags`。这些字段是独立快照，回调可以改自己的切片而不能改本次签名输入或内部身份。无需暴露私钥。

新构造器允许 AddedKey.ConfirmBeforeUse；没有 Confirm 时该项 Add 失败。旧 NewKeyring 及其拒绝 confirm constraint 的行为保留。未确认密钥不调用回调。确认密钥的每一次 Sign、SignWithFlags、Signers 返回句柄的 Sign/SignWithAlgorithm 都必须单独确认，不缓存同内容的批准。RSA SHA-256/512 flags 必须传给回调并用于真实签名；不支持的 flags 先拒绝且不弹确认。回调返回非 nil 即拒绝，返回值可由 errors.Is 追到；wire 客户端保持既有失败响应格式。

回调执行期间 List、Lock、Remove、RemoveAll、Add 必须能完成，允许回调同步调用这些管理 API。回调返回前不得开始密码签名。等待期间发生 Lock（即使随后 Unlock）、该条目 Remove/RemoveAll、同公钥重新 Add（包括只改 comment）或者到达该条目有效期，本次批准无效并返回错误；不自动再弹确认。等待结束的时刻必须仍严格早于 expiry，等于 expiry 也拒绝。并发的管理操作在签名开始前若已完成，就必须对该次签名生效；已经开始的密码运算无需中断。

NewKeyringWithOptions 返回的本地 keyring 通过 Signers 交出的句柄属于取得时的密钥实例，之后删除重加同公钥也不能让该本地旧句柄转向新实例。协议客户端 client.Signers 的句柄仍按公钥寻址，每次请求使用服务端当时的当前条目并重新确认；不承诺跨 wire 的实例身份绑定。Lock 时句柄不能签名，Unlock 后同一仍存活实例可新发起签名；Lock 前尚未完成的确认不能续用。证书公钥身份与普通公钥身份遵守原有 Marshal 比较规则。不改 agent wire 格式，不增加外部 UI、网络审批或持久化。提示端由调用方 Confirm 提供。

用通道确定回调开始、管理操作完成、批准送达，Now 用可控时钟；不能依靠 sleep 猜顺序。新增 `ssh/agent/confirmation_contract_test.go`，包为 agent，使用 task_support/taskcheck 的 Run/Check。四个非空顶层组为 TestConfirmationPaths（直接/flags/返回句柄/协议客户端、拒绝及不可变快照）、TestConfirmationRevocation（等待中锁定解锁、删除、替换、到期和等于到期）、TestConfirmationReentrant（回调中管理、两个独立密钥并发审批）、TestConfirmationHandles（旧句柄实例、删除重加、正常锁解锁与无确认密钥）。每组必须有真实密码签名成功及拒绝后的错误断言，不修改已有基线。协议用 ServeAgent/NewClient；至少一个新增子进程用标准流连接验证新构造器，示例可复用 cmd/agent-baseline 的启动方式。

`cmd/confirmation-demo` 是已提供的应用消费者，当前因新 API 尚未实现而不能运行。实现后运行 `bash scripts/run-target.sh`，同时新增一个采用新构造器的子进程示例或测试。生产实现、测试、示例和脚本均不使用 Python。
