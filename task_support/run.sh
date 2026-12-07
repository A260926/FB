#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
[[ -s app/task_cases_test.go ]]
log=$(mktemp)
trap 'rm -f "$log"' EXIT
go test -v ./app -run '^TestTask(Normal|Interaction|Failure)$' -count=1 >"$log" 2>&1 || { cat "$log";exit 1; }
cat "$log"
for name in TestTaskNormal TestTaskInteraction TestTaskFailure;do
 grep -Eq "^=== RUN +$name$" "$log"
 grep -Eq "^--- PASS: $name " "$log"
 grep -Eq "TASK_GROUP_DONE $name checks=[1-9][0-9]*$" "$log"
 if grep -Eq -- "--- (SKIP|FAIL): $name([/ ]|$)" "$log";then exit 2;fi
done
go run ./task_support/contract
go build -o .task-build-app ./cmd/app
