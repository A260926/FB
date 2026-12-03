#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

# Keep the offline example runnable from a restricted shell whose exported
# GOCACHE points at a path that cannot be initialized; see task_support/check.sh.
if [ -n "${GOCACHE:-}" ] && ! mkdir -p "$GOCACHE" 2>/dev/null; then
  unset GOCACHE
fi
if [ -z "${GOCACHE:-}" ]; then
  export GOCACHE="$(mktemp -d "${TMPDIR:-/tmp}/go-build-cache.XXXXXX")"
fi

env GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off GOMAXPROCS=4 go run ./task_support
