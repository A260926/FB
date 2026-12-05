Run baseline: bash task_support/run.sh baseline
Run new regressions: bash task_support/run.sh target
Add viewport_test.go in package tview. The required top-level tests are TestViewportCoordinates, TestViewportFocus, TestViewportCapture. Use taskcheck.Run(t, func(c *taskcheck.C) { ... c.Check(actual == expected, "description") ... }) from github.com/rivo/tview/task_support/taskcheck; every group must exercise production code and return normally. See taskcheck/check.go. Add a Go example using the new API. Dependencies are vendored; no downloads are required.
