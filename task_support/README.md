运行现有代码：bash task_support/run.sh baseline。
完成公开需求后：bash task_support/run.sh target。
新增 compression_pool_test.go，package handlers，分别实现 TestPoolAdmission、TestPoolReuse、TestPoolFailure。
每组使用 taskcheck.Run(t, func(c *taskcheck.C) { c.Check(condition, "description") })；import 路径为 github.com/gorilla/handlers/task_support/taskcheck。
所有组须有实际内容断言并正常返回，不可跳过。run-checks.sh 检查各组运行、通过、非零断言和整次正常结束。
consumer/main.go 是既定调用端，会调用新增池 API，实际安排等待取消并独立解码两个响应；没有提供池实现。
examples/pool/main.go 由实现者补充；target 先清空 out，再生成并核对新报告，之后运行示例。
