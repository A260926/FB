#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cc -std=c99 -Wall -Wextra -Wpedantic -I. tests/opl3_snapshot_test.c opl3.c -lm -o "$out/snapshot_test"
"$out/snapshot_test"
printf '%s\n' SNAPSHOT_TESTS_OK
