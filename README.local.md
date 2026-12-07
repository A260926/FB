本地 XZ/LZMA2 附件解码组件

本目录包含上游 Go 解码器/编码器、正常测试素材和本地有限输入发生器，没有第三方模块。
运行 GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off go run ./devcheck/baseline 可看到合法双 chunk、多 block、带 padding 的拼接 stream，以及字典4096但解码输出262144字节的有限对照。
devcheck/fixture 只生产小于等于512KiB的本地样本，不访问网络、不提取文件、不执行解码内容。testdata/enwik7 是上游原有 benchmark 数据，保留以保证原测试与可选基准引用闭合。
未来实现入口 bash task_support/run.sh target；新增 API 和文件要求以任务说明为准。
Go >=1.20。上游源码和素材使用仓库 LICENSE；devcheck 与 task_support 为本地新增运行支架，不是上游已有功能。它们不实现资源预算。
