#!/bin/sh
set -eu
case "${1:-baseline}" in baseline|target) task_case=${1:-baseline};; *) echo 'use baseline or target' >&2; exit 2;; esac
task_build=$(mktemp -d "${TMPDIR:-/tmp}/workbench.XXXXXX")
trap 'rm -rf "$task_build"' EXIT HUP INT TERM
make -j6 BUILD="$task_build" CASE="$task_case" run
