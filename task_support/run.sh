#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOTELEMETRY=off
# In some sandboxed evaluation environments the ambient GOCACHE/GOMODCACHE
# paths are not traversable; fall back to a writable per-run cache so the
# regression flow is unaffected. When the ambient caches work they are kept.
if ! mkdir -p "${GOCACHE:-}" 2>/dev/null || [ -z "${GOCACHE:-}" ]; then
  export GOCACHE="${TMPDIR:-/tmp}/taskapp-gocache"
  mkdir -p "$GOCACHE" 2>/dev/null || export GOCACHE=.task-gocache
fi
if [ -n "${GOMODCACHE:-}" ] && ! mkdir -p "$GOMODCACHE" 2>/dev/null; then
  export GOMODCACHE="${TMPDIR:-/tmp}/taskapp-gomodcache"
  mkdir -p "$GOMODCACHE" 2>/dev/null || true
fi
[[ -s app/task_cases_test.go ]]
# mktemp(1) may target a sandbox-blocked per-user temp dir; create the log
# under the writable TMPDIR (or the repo) instead.
log="${TMPDIR:-/tmp}/taskapp-run-$$-${RANDOM}.log"
: >"$log" 2>/dev/null || log=".task-run-$$.log"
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
