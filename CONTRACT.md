# 本地表单身份与操作链
Node 22.13+，浏览器支持 IndexedDB。npm start 提供页面；无 npm 安装。系统 Chrome 用于未来浏览器回放，CHROME 可指定路径。

保留 createController({account,dbName,transport}) 与 setAccount/createDraft/editDraft/list。account 为 guest/alice/bob；空串是退出。createDraft(localId,body) 创建当前身份下唯一草稿，重复编号拒绝；editDraft(localId,body) 更新完整文本快照。list() 返回当前身份记录，至少有 localId/body/serverId（尚未绑定为null）/status（draft/pending/sending/synced）。提交成功后草稿仍可编辑；UI文本用textContent。

新增 flush()、adoptDrafts(plan)。flush 对当前非访客账号的每个草稿按因果次序发送：首次 create 返回的 serverId 在持久事务内绑定本地编号，再允许发该草稿的 patch；不得将 localId 当 serverId 发出。允许不同草稿独立推进，处理调用时快照，之后的编辑留到下一次 flush。正在发送的快照必须保持原 opId 和 body；发送中编辑为后继 patch，前驱被确认不能删掉最新文本。重建控制器/刷新后仍保留此依赖。网络拒绝时 flush 拒绝并保留同一操作，不能盲生成新create。相同操作重试 payload/opId 均相同。同控制器重入 flush 必须复用或排队而不重复并发发送。跨标签同时发送不要求分布式租约，但每次持久状态更新不得覆盖另一控制器的新编辑。

transport(op) 返回 {serverId,revision}，异常是未确认结果。op 是 {kind:'create',account,opId,body} 或 {kind:'patch',account,opId,serverId,body}。随附HTTP服务在进程生命周期内按 account+opId 保存成功回执，重复操作返回原回执而不重复修改，测试中的重新加载指前端控制器，不要求服务器重启。若请求已被服务端接受但响应丢失，新的控制器必须用原操作身份恢复绑定。setAccount 返回后，切换前未决响应不可修改任何账号的本地状态；回原账号以原opId重新取回执。空账号下list为空，create/edit/flush/adopt拒绝；guest可本地编辑但flush拒绝且不发网络。

adoptDrafts(plan) 只允许登录账号调用，将全部guest草稿一次性迁入当前账号，成功才删除guest记录；不发网络。plan数组只描述同localId碰撞项，每项 {localId,decision:'keep-target'|'replace-target'|'rename',newLocalId?}。无碰撞自动迁入；keep-target保留目标并舍弃源；replace-target用访客内容替换尚未开始发送的目标；rename将访客移到newLocalId。目标已经发送过或绑定serverId不得replace；源一旦尝试过发送也不得迁移。所有碰撞必须有且只有一个决定，未知项/非法选项/重复项/空编号/最终编号相撞一律拒绝。必须在一个IndexedDB事务中验证和提交两边状态，任一末项非法时两边完全不变。不能先删访客、逐条迁移再补偿。迁移来的草稿需获得归属于目标账号的新操作身份，不能复用其他账号的回执；keep-target保留原目标身份。并发两个adopt调用不可重复迁入，后调用看到已迁空源时返回空结果。返回 {moved:number,discarded:number}，空源 {moved:0,discarded:0}。

页面补充同步队列与草稿归属迁入操作，展示临时编号与服务端编号，账号切换不得误报其他人的成功。新增 tests/identity.browser.mjs 与 examples/identity.browser.mjs，都导出 async run({check})；测试至少4个真实断言，例程至少1个。node task_support/target.mjs 会调用固定消费者再运行这些模块，缺文件/空文件/无断言/异常/超时失败；它会先删out并在成功后输出out/identity.json。请覆盖创建回执丢失、发送中编辑、切换身份迟到回执和迁移冲突的原子失败。
