#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

# The Go build cache must be writable for the offline checks. Some restricted
# shells export a GOCACHE on a shared path that cannot be initialized from the
# current process; fall back to a private temp cache so this single command
# stays self-contained. A usable GOCACHE (the normal grading environment) is
# left untouched.
if [ -n "${GOCACHE:-}" ] && ! mkdir -p "$GOCACHE" 2>/dev/null; then
  unset GOCACHE
fi
if [ -z "${GOCACHE:-}" ]; then
  export GOCACHE="$(mktemp -d "${TMPDIR:-/tmp}/go-build-cache.XXXXXX")"
fi

bash task_support/baseline.sh
output=$(mktemp "${TMPDIR:-/tmp}/check-output.XXXXXX")
trap 'rm -f "$output"' EXIT
env GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off go test -count=1 -v ./tests | tee "$output"
grep -Eq '^--- PASS: Test' "$output"
