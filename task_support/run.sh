#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GOENV=off GOFLAGS=-mod=vendor GOPROXY=off GOSUMDB=off GOTOOLCHAIN=local
export GOCACHE="${GOCACHE:-${TMPDIR:-/tmp}/workbench-go-build}"
export GOMODCACHE="${GOMODCACHE:-${TMPDIR:-/tmp}/workbench-empty-modcache}"
if [[ "${1:-}" == baseline ]]; then
 go test . -run '^TestBaseline$' -count=1 -v
else
 echo 'usage: bash task_support/run.sh baseline' >&2;exit 2
fi
