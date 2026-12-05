Run baseline: bash task_support/run.sh baseline
Run new regressions: bash task_support/run.sh target
Add takeover_test.go in package websocket with TestTakeoverNegotiation, TestTakeoverStream, TestTakeoverPrepared. Each top-level test uses taskcheck.Run(t, func(c *taskcheck.C) { ... c.Check(actual == expected, "description") ... }) from github.com/gorilla/websocket/task_support/taskcheck; run assertions on production code and return normally. See taskcheck/check.go. Add a Go example for the new settings. The root package, its upstream tests and the fixed proxy dependency are included.
