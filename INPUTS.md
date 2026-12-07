# 浏览器Git部分暂存的三基底与索引提交：公开输入

原创合成数据。

head/index/worktree为UTF8文本string或null，null表示不存在，空串为现存空文件。真实夹具固定mode=100644。按保留CRLF/LF/无末换行的精确行token做LCS，平分先删除旧侧，最大连续非equal操作是一个change block。selectedBlocks按对应方向差异从0编号，不包含上下文。

stage以index→worktree的块构造新index；unstage以head→index撤回所选块。staged与remaining随后都用新index重算，工作树原字节永不被更改。支持<=200行普通文件；binary/symlink/gitlink/未合并索引/rename明确拒绝。source快照绑定HEAD对象、index内容、worktree摘要，提交须保护真实index.lock和原子替换，不能强抢别人的锁。

fixture-check真实创建独立临时Git仓并读回三版本，不实现部分暂存。夹具中stable和gamma是不变分隔行，使ALPHA、beta edited、delta extra形成可独立选择的块；不能把相邻替换误当两块。仅额外依赖已安装Git，Node服务须禁仓库hooks、external diff和filters。

固定消费者只是最小接口见证，不含目标应用实现。
