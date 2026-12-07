Run `bash task_support/run.sh baseline` to execute the existing Go tests and a
small capability probe. The original ordinary for-if behavior uses raw candidate
counts; a macro can already render a finite tree. The probe then reports that
native recursive-for syntax and loop-value calls are currently unavailable.
The probe is a command, so it is not executed by the future target test mode.

For the recursive-loop extension, add `recursive_target_test.go` here using
package `tasksupport`. The required top-level groups are
`TestRecursiveFilteredSequence`, `TestRecursiveLoopFrames`, and
`TestRecursiveRendering`. Import
`github.com/tyler-sommer/stick/task_support/taskcheck` and wrap each group with
`taskcheck.Run(t, func(c *taskcheck.C) { ... })`; use `c.Check` for executed
content assertions. Ordinary testing helpers are also available.

Run `bash task_support/run.sh target` after implementing the extension. It runs
the complete repository suite with the race detector, requires all three groups
to complete normally with at least one recorded check each, and rejects skipped
groups or descendants. Missing, empty, and uncollected target files fail. No
feature target test or target implementation is supplied in the initial tree.

The Go dependency is included in `vendor`, including its license. Both modes
use `-mod=vendor`, `GOPROXY=off`, `GOSUMDB=off`, and `GOTOOLCHAIN=local`.
Only a local Go toolchain and Bash are required; no module installation step is
necessary. Build artifacts use a temporary-directory cache.
