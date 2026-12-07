现有能力基线：`bash task_support/run.sh baseline`。新入口完成后：`bash task_support/run.sh target`。

新增 isolated_runs_test.go 使用外部包 gotaskflow_test，导入 github.com/noneback/go-taskflow/task_support/taskcheck。每个要求的顶层测试按如下方式记录实际断言：

```go
func TestIsolatedRuns(t *testing.T) {
    taskcheck.Run(t, func(c *taskcheck.C) {
        // 在此执行真实生产入口，并对返回结果调用：
        c.Check(actual == expected, "unexpected result: %v", actual)
    })
}
```

同样组织 TestLazyRunGraph、TestRunObservations。Run 的签名为 Run(*testing.T, func(*C))，Check 为 Check(bool, string, ...interface{})。示意中的 actual/expected 由真实操作产生。每组至少执行一条内容断言并正常返回；缺失、跳过、空组和进程提前退出均不会通过入口检查。支架只检查组确实执行，具体覆盖内容仍需人工审查。

运行只使用随包生产源码、Go标准库和本机Go工具链；run.sh固定GOTOOLCHAIN=local、GOPROXY=off、GOSUMDB=off和GOWORK=off。缓存落系统临时目录，不参与交付。
