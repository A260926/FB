现有能力基线：`bash task_support/run.sh baseline`；新能力完成后：`bash task_support/run.sh target`。

新增 concurrent_cycle_test.go 使用外部包 di_test，导入 github.com/sarulabs/di/v2/task_support/taskcheck。TestConcurrentCycles、TestAttemptRetirement、TestScopeCycleIsolation 每组使用下述接口组织真实操作和断言：

```go
taskcheck.Run(t, func(c *taskcheck.C) {
    // actual 和 expected 来自实际取值、错误或释放结果。
    c.Check(actual == expected, "unexpected result: %v", actual)
})
```

Run 的签名为 Run(*testing.T, func(*C))，Check 为 Check(bool, string, ...interface{})。每组应执行内容断言并正常返回；入口拒绝缺失、空组、跳过和进程提前退出。支架只证明测试组确实运行，内容的充分性仍需人工判断。

run.sh固定GOTOOLCHAIN=local、GOPROXY=off、GOSUMDB=off、GOWORK=off，只依赖本机Go工具链、标准库和随包源码。生产源码无第三方导入；所选go.mod去掉了上游未随包提供测试所需的testify依赖，未改动生产算法。
