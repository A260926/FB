本目录为Resty固定上游生产源码子集，原始来源见UPSTREAM.json与LICENSE；固定依赖已随vendor提供，版本见DEPENDENCIES.json。
运行：sh support/baseline.sh。本地Go >=1.23；脚本启用GOTOOLCHAIN=local、GOPROXY=off及-mod=vendor，不下载模块。
baselinechecks以标准net/http Handler和httptest.ResponseRecorder提供确定性的HTTP输入，通过真实Resty公开API和RoundTripper执行；不监听端口，不访问在线服务或账号。计数流用于记录输入流的关闭，不代替Resty算法。
