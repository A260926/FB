#!/bin/sh
set -eu
cache_dir=$(mktemp -d "${TMPDIR:-/tmp}/workbench-go.XXXXXX")
trap 'rm -rf "$cache_dir"' EXIT HUP INT TERM
export GOCACHE="$cache_dir" GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off
exec_result=0
go test ./... -count=1 -v "$@" || exec_result=$?
exit "$exec_result"
