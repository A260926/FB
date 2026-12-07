# 上传接管与终态
环境Node 22.13+、零npm运行依赖。npm start可看初始页面，既有/upload与/download保持兼容；新会话接口不改上游Resumable分片算法。以下所有状态必须落盘到传入root，关闭服务再用同一root启动可继续。一个root同一时刻只有一个服务进程，无需多主机协调。

createServer({root,staticRoot?,hooks?}) 仍从server/http.mjs导出，返回尚未listen的http.Server。新POST /sessions接受JSON {name,size,chunkSize}，size与chunkSize为正整数、size<=1048576、chunkSize<=size；响应201 {id,resumeKey,ticket:{generation:1,token}}。id、resumeKey、token各自随机，凭证至少128位；不可由文件名/编号推导。固定metadata不可随接管修改。分片数为ceil(size/chunkSize)，编号从1开始。为避免引入鉴权系统，resumeKey是这个会话持有者的恢复凭证，不做账号管理；不写入页面日志或下载地址。

POST /sessions/:id/takeover 头X-Resume-Key，JSON {expectedGeneration,requestId}，requestId非空字符串。当前active且expected等于当前generation时原子颁发下一代ticket并持久化requestId的原始请求与结果后返回200 {generation,token}。同requestId、同expected重放返回原结果，不能再递增；同requestId改expected返回409。两个不同requestId竞争同expected只能一个200、另一个409；响应丢失后同请求重放在重启后仍成立。已经complete或cancelled的会话不重放旧成功票据，分别409/410。错误恢复凭证403，未知会话404；不接受不带凭证的接管。

GET /sessions/:id 用X-Resume-Key查询，200 {state:'active'|'complete'|'cancelled',generation,received:[按升序的分片号],sha256:null|string}，不返回token。分片GET/POST /sessions/:id/chunks 使用Authorization: Bearer token及X-Upload-Generation，query沿用Resumable的resumableChunkNumber；POST是原始octet字节，长度必须正好是该编号的预期长度。有效票据GET已接收分片200，缺片404；POST持久化成功200；相同编号相同内容重试200，不同内容409且保留原字节。无效token403、已失效旧代票据409、cancelled410；旧代错误不能被误当缺片。接管保留已提交分片但废除旧代尚在收包/发布中的请求，必须在真正发布分片前再次核对代次及终态。body异常和非法长度不能成为已接收分片。

POST /sessions/:id/complete 同样使用当前ticket，无body。缺片409；全部持久分片按编号拼接后发布唯一对象，返回200 {state:'complete',sha256,bytes}。同当前ticket重复complete返回同结果。GET /objects/:id只有complete后200返回完整字节；active/cancelled为404。DELETE /sessions/:id 用X-Resume-Key取消active：204表示取消裁决已持久化，此后任何代次的在途POST/complete不能发布字节或对象；重复取消204，complete后取消409且不能删对象。cancel与complete竞态以首次持久终态为准，两个终态不可都成功。接管、取消、分片发布、完成发布必须共用可解释的串行化边界，不能只在HTTP入口检查一次。

POST /maintenance/collect返回200 {removed:number}，只删除cancelled会话的分片、未提交暂存和未完成合并输出；保留拒绝旧请求的终态记录，保留complete对象。取消完成后即使旧body稍后结束或服务重启，collect反复执行也不能复活会话。未知会话不得由分片请求重新创建。原/upload的兼容暂存不在此回收范围。无需定时器、容量策略或多机GC。

为重放竞态，生产调用链在完整收完body但发布前调用await hooks.beforeChunkPublish?.({id,generation,chunkNumber})，在合并完成但发布对象/终态前调用await hooks.beforeCompletePublish?.({id,generation})。hook正常为空；测试可用Promise闸门暂停，不能把它放在持有取消/接管所需的锁内部导致死锁。闸门后仍走真实发布路径。抛异常为失败请求，不记成功。

client/uploader.mjs新增createSessionUploader({base='',chunkSize=262144,storage=localStorage,fetchImpl=fetch,makeResumable=opts=>new globalThis.Resumable(opts)})，返回open(file)、start()、cancel()、snapshot()。file有name/size/lastModified，真实File由页面提供。storage是同步getItem/setItem/removeItem接口，只使用固定键attachment-session。首次open使用min(chunkSize,file.size)创建会话并持久保存id/resumeKey/ticket/file特征；再次open同文件先生成并持久保存{expectedGeneration,requestId}，再请求takeover，失败保留原请求，重试/刷新必须重放它；成功才替换ticket并清除请求。特征不匹配拒绝且保留旧描述。一次实例内open不可并发重入。snapshot返回{id,generation,state,pendingRequestId:null|string}，不返回token或resumeKey。采用新版票据前停止旧Resumable；新实例设置forceChunkSize:true、method:'octet'、testChunks:true、target:/sessions/id/chunks、uploadMethod:'POST'、headers函数给出该实例固定ticket、generateUniqueIdentifier返回id；忽略旧实例的fileSuccess/fileError迟到回调；当前实例fileSuccess后真实调用complete，成功才标记complete。start触发真实Resumable.upload；cancel先本地abort/cancel，再发DELETE，成功标记cancelled并持久化，失败保留可重试状态。已cancelled的描述再次open拒绝，需页面明确放弃本地描述后才能新建。页面接入新客户端，支持刷新后重新选择同一File继续、接管、明确取消及终态显示。

新增tests/takeover.test.mjs，导出cases数组至少3项{name,async run({check,createServer,root})}，每项至少1个真实check(boolean,message)，无skip入口；分别覆盖票据重放与竞争、迟到分片/complete撤权、重启后取消清理。新增examples/takeover.mjs导出async run({check,createServer,root})，至少1个断言并真实调用新接口。实现、新测试与示例使用原生JS。node task_support/target.mjs会先运行固定消费者，清旧out，再调用新测试和示例；子进程早退出、缺文件、空模块、零组、零断言、全跳过、错误退出或旧输出均失败。
