#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
go_work=$(mktemp -d "${TMPDIR:-/tmp}/ln-field-task.XXXXXX")
trap 'rm -rf "$go_work"' EXIT
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOMAXPROCS=2
export GOFLAGS='-p=2 -mod=vendor'
export GOCACHE="$go_work/cache" GOMODCACHE="$go_work/mod" GOPATH="$go_work/path"
if [[ $mode == target ]]; then
 test -s ln/field_surface.go
 test -s ln/field_trace.go
 test -s ln/field_trace_test.go
 test -s examples/field_strokes/main.go
 cp task_support/fixed_consumer.go.txt ln/task_fixed_consumer_test.go
 trap 'rm -f ln/task_fixed_consumer_test.go; rm -rf "$go_work"' EXIT
fi
if [[ $mode == target ]]; then
  test -s ln/field_trace_test.go
  output_log=$(mktemp "${TMPDIR:-/tmp}/ln-field-log.XXXXXX")
  trap 'rm -f "$output_log" ln/task_fixed_consumer_test.go; rm -rf "$go_work"' EXIT
  set +e
  go test -count=1 -v ./ln -run '^(TestFieldSheets|TestFieldEvents|TestFieldRender|TestFixedFieldConsumer)$' >"$output_log" 2>&1
  status=$?
  set -e
  cat "$output_log"
  [[ $status == 0 ]] || exit "$status"
  for group in TestFieldSheets TestFieldEvents TestFieldRender; do
    grep -Eq "^=== RUN +${group}$" "$output_log"
    grep -Eq "^--- PASS: ${group} " "$output_log"
    if grep -Eq "^[[:space:]]*--- (SKIP|FAIL): ${group}([/ ]|$)" "$output_log"; then exit 4; fi
    grep -Eq "TASK_GROUP_DONE ${group} checks=[1-9][0-9]*$" "$output_log"
  done
  grep -qx 'PASS' "$output_log"
fi
if [[ $mode == target ]]; then
 grep -q '^--- PASS: TestFixedFieldConsumer ' "$output_log"
 mkdir -p .task-build
 rm -f .task-build/field-strokes.svg
 go run ./examples/field_strokes .task-build/field-strokes.svg > .task-build/example.log
 cat .task-build/example.log
 grep -Eq '^FIELD_STROKES_OK world=[1-9][0-9]* projected=[1-9][0-9]*$' .task-build/example.log
 test -s .task-build/field-strokes.svg
 grep -q '<svg' .task-build/field-strokes.svg
 grep -q '<polyline' .task-build/field-strokes.svg
fi
go test -count=1 -v ./ln -run '^TestBaseline$'

