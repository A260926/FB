#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cc -std=c99 -I. task_baseline/probe.c opl3.c -lm -o "$out/probe"
"$out/probe"
printf '%s'\\n BASELINE_OK
