# Local development support

Requires Go 1.25.4 or a compatible installed Go 1.25 toolchain. Dependencies are included in vendor; no PostgreSQL installation is needed for these commands.

From the source root:

```sh
test -s vendor/modules.txt
bash task_support/run.sh initial
# After adding the requested feature and tests:
bash task_support/run.sh target
```

The initial mode builds the production executable, opens a real lib/pq connection to the local protocol fixture, calls Client.Query for SELECT and UPDATE, dispatches the real query HTTP route, and checks the embedded home page. It also checks that /api/timeline is absent. The baseline mode checks the same existing behavior without requiring the new route to remain absent. Target mode runs the three requested test groups and then this compatibility smoke check. It fails if pkg/api/timeline_task_test.go is missing or empty, a group is absent/skipped/failing, or no actual taskcheck checks complete. It rejects skipped subtests and abnormal process exit too. The support checker does not judge whether assertions cover the feature; write meaningful content assertions.

In pkg/api/timeline_task_test.go use package api (or api_test with exported routes), and import github.com/sosedoff/pgweb/task_support/taskcheck. Wrap each named test body in taskcheck.Run(t, func(c *taskcheck.C) { ... }); call c.Check(condition, format, args...) for its actual checks. The three names are TestTimelineSteps, TestTimelineCancel and TestTimelineSession. No target implementation or target tests are included in the starting source.

Package task_support/pgfixture is a small PostgreSQL simple-query protocol peer. Start(handler) returns a server with URL(), Queries() and Close(). A handler receives a Conn with a stable ID and SQL text and returns Reply. Columns, Rows and Tag control normal results; ErrorCode and ErrorMessage control a PostgreSQL error response; State is the ReadyForQuery transaction status byte (I, T or E; omitted defaults to I). Handlers run on each connection's goroutine, so use channels and synchronized state for deterministic interleavings. Queries() records connection IDs and SQL. CancelRequests records backend IDs from wire CancelRequest packets; SQL-based cancellation is handled by your handler like any other SQL. Different connections can call the handler concurrently. This fixture supplies neither a SQL engine nor transaction/savepoint behavior: tests must model the statements they use and return appropriate protocol states. Do not interpret a sequence of recorded SQL strings alone as proof of correct database state.

The browser assets are embedded from static/data.go when Go builds. For manual UI work PGWEB_ASSETS_DEVMODE=1 serves ./static directly. The smoke check is a Go HTTP route dispatch, not a browser automation check.
